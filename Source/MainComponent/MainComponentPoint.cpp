#include "MainComponentPoint.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponentAISelection.h"
#include "MainComponentNameLinks.h"
#include "TestMode/TestModeStateProvider.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Assistant/AIChatComponent/AIChatComponent.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AskSynthyControl.h"
#include "UI/Assistant/PartLitWash.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include <set>

// Concern: what a box over the project points at (cards, tracks, clips, the cables between cards, or one control), the
// numbered outlines it leaves, and the lifecycle of those outlines against the chips and the messages sent.

namespace {
using synth::namelinks::PartKind;
using synth::namelinks::PartRef;
using synth::ui::PointOverlay;

juce::String kindWordOf(PartKind kind) {
    return kind == PartKind::card ? "card" : (kind == PartKind::track ? "track" : "clip");
}

class ProbeComponent : public juce::Component {
public:
    ProbeComponent() {
        setInterceptsMouseClicks(false, false);
        setComponentID("aiPoint");
        setSize(1, 1);
    }
};
} // namespace

MainComponentPoint::MainComponentPoint(MainComponentNameLinks& links, std::function<juce::Rectangle<int>()> workArea)
    : links_(links)
    , probe_(std::make_unique<ProbeComponent>()) {
    PointOverlay::Callbacks callbacks;
    callbacks.workArea = std::move(workArea);
    callbacks.pick = [this](juce::Rectangle<int> box, std::optional<juce::Point<int>> click) {
        const auto chat = chat_;
        if (chat == nullptr)
            return PointOverlay::PickResult::nothing;
        if (chat->selectionChips().nextPointNumber() == 0)
            return PointOverlay::PickResult::full;
        return add(click ? resolveClick(*click) : resolveBox(box));
    };
    callbacks.candidates = [this](juce::Component* before) { return candidates(before); };
    callbacks.pickCandidate = [this](const PointOverlay::Candidate& candidate) {
        if (chat_ == nullptr || chat_->selectionChips().nextPointNumber() == 0)
            return PointOverlay::PickResult::full;
        Resolved resolved;
        resolved.text = candidate.name;
        const auto& part = candidateParts_[(size_t)candidate.index];
        if (part) {
            resolved.parts = {*part};
            resolved.text = textOf(resolved.parts, 0);
        } else {
            resolved.fallback = candidate.area; // a control
        }
        return add(resolved);
    };
    callbacks.candidateLit = [this](const PointOverlay::Candidate* candidate) {
        if (candidate == nullptr) {
            links_.wash().lightOff(litCandidate_);
            litCandidate_ = {};
            return;
        }
        litCandidate_ = candidate->name;
        links_.wash().lightUp(candidate->area, candidate->name);
    };
    callbacks.outlineArea = [this](int number) { return areaOf(number); };
    callbacks.outlineHover = [this](int number) { hoverOutline(number); };
    overlay_ = std::make_unique<PointOverlay>(links_.host, std::move(callbacks));
    links_.host.addAndMakeVisible(*probe_);
    synth::testmode::setStateProvider(*probe_, [this](juce::DynamicObject& into) { addProbe(into); });
}

MainComponentPoint::~MainComponentPoint() {
    if (chat_ != nullptr)
        chat_->selectionChips().points = {};
}

void MainComponentPoint::connect(synth::AIChatComponent& chat) {
    chat_ = &chat;
    auto& hooks = chat.selectionChips().points;
    hooks.requested = [this] { overlay_->start(); };
    hooks.toggle = [this] { overlay_->toggle(); };
    hooks.removed = [this](int number) { drop(number); };
    hooks.lit = [this](int number, bool on) { lightFromChip(number, on); };
    hooks.sent = [this](bool carriesPoints) {
        if (!carriesPoints) {
            clearSentPoints();
            return;
        }
        for (auto& point : points_)
            point.sent = true;
        overlay_->markSent();
    };
    hooks.cleared = [this] { clearAll(); };
    overlay_->watch(chat);
}

MainComponentPoint::Point* MainComponentPoint::find(int number) {
    for (auto& point : points_)
        if (point.number == number)
            return &point;
    return nullptr;
}

std::vector<int> MainComponentPoint::liveNumbers() const {
    std::vector<int> numbers;
    for (const auto& point : points_)
        numbers.push_back(point.number);
    return numbers;
}

juce::Rectangle<int> MainComponentPoint::areaOf(int number) {
    const auto* point = find(number);
    if (point == nullptr)
        return {};
    if (point->parts.empty())
        return point->fallback;
    juce::Rectangle<int> all;
    for (const auto& part : point->parts)
        all = all.getUnion(links_.areaOf(part));
    return all;
}

void MainComponentPoint::light(int number, bool on) {
    const auto name = synth::namelinks::pointRef(number).name;
    if (on) {
        links_.wash().lightUp(areaOf(number), name);
        litNumber_ = number;
    } else {
        links_.wash().lightOff(name);
        if (litNumber_ == number)
            litNumber_ = 0;
    }
}

void MainComponentPoint::select(int number, bool additive) {
    const auto* point = find(number);
    if (point == nullptr)
        return;
    links_.wash().lightOff(synth::namelinks::pointRef(number).name);
    const auto parts = point->parts; // selecting can rebuild what holds the link
    for (size_t i = 0; i < parts.size(); ++i)
        links_.select(parts[i], additive || i > 0);
}

void MainComponentPoint::lightFromChip(int number, bool on) {
    light(number, on);
    synth::namelinks::setAppLit(on ? std::optional<PartRef>(synth::namelinks::pointRef(number)) : std::nullopt);
    litNumber_ = on ? number : 0;
}

void MainComponentPoint::hoverOutline(int number) {
    if (litNumber_ != 0 && litNumber_ != number)
        light(litNumber_, false);
    litNumber_ = number;
    if (number != 0)
        light(number, true);
    synth::namelinks::setAppLit(number != 0 ? std::optional<PartRef>(synth::namelinks::pointRef(number))
                                            : std::nullopt);
}

// ---- what a box means

juce::String MainComponentPoint::textOf(const std::vector<PartRef>& parts, int cables) const {
    juce::StringArray words;
    for (const auto& part : parts) {
        if (part.kind != PartKind::clip) {
            words.add(part.name);
            continue;
        }
        const synth::ClipId id{part.id.getLargeIntValue()};
        const auto* clip = links_.doc.getClip(id);
        const auto* track = links_.doc.getTrackForClip(id);
        if (clip == nullptr) {
            words.add(part.name);
            continue;
        }
        auto name = synth::selectionctx::oneLine(clip->name);
        if (name.isEmpty() && track != nullptr)
            name = synth::selectionctx::oneLine(track->name);
        const auto bars =
            synth::selectionctx::barSpan(clip->startBeat, clip->startBeat + clip->lengthBeats,
                                         synth::ui::beatsPerBarFor(&links_.graph.getAudioEngine().getTransport()));
        words.add((name.isEmpty() ? juce::String("Clip") : name) + ", bars " + synth::selectionctx::barsText(bars));
    }
    if (cables > 0)
        words.add(cables == 1 ? juce::String("cable") : juce::String(cables) + " cables");
    return words.joinIntoString(", ");
}

std::optional<MainComponentPoint::Resolved> MainComponentPoint::resolveBox(juce::Rectangle<int> box) {
    Resolved resolved;
    std::set<juce::uint32> cardIds;
    for (const auto& part : links_.parts()) {
        const auto area = links_.areaOf(part);
        if (area.isEmpty() || !area.intersects(box))
            continue;
        resolved.parts.push_back(part);
        if (part.kind == PartKind::card)
            cardIds.insert((juce::uint32)part.id.getLargeIntValue());
    }
    int cables = 0;
    for (const auto& cable : links_.graph.buildVisibleCables())
        if (cable.id.srcUid != cable.destNodeId && cardIds.count(cable.id.srcUid) > 0 &&
            cardIds.count(cable.destNodeId) > 0)
            ++cables;
    if (resolved.parts.empty())
        return std::nullopt;
    resolved.text = textOf(resolved.parts, cables);
    return resolved;
}

std::optional<MainComponentPoint::Resolved> MainComponentPoint::resolveClick(juce::Point<int> at) {
    // A control under the pointer is the point alone ("Cutoff on Filter"); otherwise the innermost part there.
    if (auto* under = overlay_->componentBeneath(at)) {
        auto label = synth::ui::asksynthy::cardControlLabel(under);
        if (label.isEmpty())
            label = synth::ui::asksynthy::mixerControlLabel(under);
        if (label.isNotEmpty()) {
            Resolved resolved;
            resolved.text = label;
            resolved.fallback = links_.host.getLocalArea(under, under->getLocalBounds());
            return resolved;
        }
    }
    Resolved resolved;
    int smallest = std::numeric_limits<int>::max();
    for (const auto& part : links_.parts()) {
        const auto area = links_.areaOf(part);
        if (area.isEmpty() || !area.contains(at) || area.getWidth() * area.getHeight() >= smallest)
            continue;
        smallest = area.getWidth() * area.getHeight();
        resolved.parts = {part};
    }
    if (resolved.parts.empty())
        return std::nullopt;
    resolved.text = textOf(resolved.parts, 0);
    return resolved;
}

PointOverlay::PickResult MainComponentPoint::add(const std::optional<Resolved>& resolved) {
    if (!resolved || chat_ == nullptr)
        return PointOverlay::PickResult::nothing;
    auto& chips = chat_->selectionChips();
    if (chips.pointCount() == 0)
        clearSentPoints(); // the first point of a new message ends what the last one pointed at
    const int number = chips.nextPointNumber();
    if (number == 0)
        return PointOverlay::PickResult::full;
    if (!chips.addPoint(number, resolved->text))
        return PointOverlay::PickResult::nothing;
    Point point;
    point.number = number;
    point.parts = resolved->parts;
    point.fallback = resolved->fallback;
    points_.push_back(point);
    lastAdded_ = number;
    overlay_->addOutline(number, areaOf(number));
    synth::namelinks::pointsChanged();
    return PointOverlay::PickResult::added;
}

std::vector<PointOverlay::Candidate> MainComponentPoint::candidates(juce::Component* before) {
    std::vector<PointOverlay::Candidate> all;
    candidateParts_.clear();
    const auto push = [&](const juce::String& name, const juce::String& kind, juce::Rectangle<int> area,
                          std::optional<PartRef> part) {
        PointOverlay::Candidate candidate;
        candidate.name = name;
        candidate.kind = kind;
        candidate.area = area;
        candidate.index = (int)all.size();
        all.push_back(candidate);
        candidateParts_.push_back(std::move(part));
    };
    if (before != nullptr) {
        auto label = synth::ui::asksynthy::cardControlLabel(before);
        if (label.isEmpty())
            label = synth::ui::asksynthy::mixerControlLabel(before);
        if (label.isNotEmpty() && before->isShowing())
            push(label, "control", links_.host.getLocalArea(before, before->getLocalBounds()), std::nullopt);
    }
    for (const auto& part : links_.parts())
        if (const auto area = links_.areaOf(part); !area.isEmpty())
            push(part.name, kindWordOf(part.kind), area, part);
    return all;
}

// ---- the outlines' lifecycle

void MainComponentPoint::drop(int number) {
    if (litNumber_ == number)
        lightFromChip(number, false);
    links_.wash().lightOff(synth::namelinks::pointRef(number).name);
    points_.erase(
        std::remove_if(points_.begin(), points_.end(), [number](const Point& p) { return p.number == number; }),
        points_.end());
    overlay_->removeOutline(number);
    synth::namelinks::pointsChanged();
}

void MainComponentPoint::clearSentPoints() {
    const bool any = std::any_of(points_.begin(), points_.end(), [](const Point& p) { return p.sent; });
    if (!any)
        return;
    overlay_->clearSent();
    points_.erase(std::remove_if(points_.begin(), points_.end(), [](const Point& p) { return p.sent; }), points_.end());
    synth::namelinks::pointsChanged();
}

void MainComponentPoint::clearAll() {
    for (const auto& point : points_)
        links_.wash().lightOff(synth::namelinks::pointRef(point.number).name);
    points_.clear();
    litNumber_ = 0;
    overlay_->clearOutlines();
    overlay_->leave();
    synth::namelinks::setAppLit(std::nullopt);
    synth::namelinks::pointsChanged();
}

void MainComponentPoint::addProbe(juce::DynamicObject& into) const {
    into.setProperty("active", overlay_->isActive());
    into.setProperty("points", chat_ != nullptr ? chat_->selectionChips().pointTexts() : juce::String());
    into.setProperty("outlines", overlay_->outlineCount());
    into.setProperty("sentOutlines", overlay_->sentOutlineCount());
    into.setProperty("candidate", overlay_->candidateName());
    into.setProperty("litNumber", litNumber_);
    into.setProperty("hint", overlay_->hint());
    into.setProperty("badgeScale", juce::String(overlay_->badgeScale(lastAdded_), 2));
}
