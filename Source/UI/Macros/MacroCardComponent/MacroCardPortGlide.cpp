// MacroCardPortGlide.cpp -- see the header. A shape change swaps the port's node, so a port is known across it by its
// side, kind and order. Each of its two legs (Left, Right; a single jack carries both) eases from the row it was drawn
// on to the row it lands on. One ShownFade is the clock: 160 ms easeOutCubic; under Reduce Motion it is an 80 ms fade
// with everything already in place; under Animations Off or off screen it lands at once.
#include "MacroCardPortGlide.h"
#include "Modules/MacroOutletModule.h"
#include "UI/Layout/ReducedMotion.h"
#include <algorithm>

namespace synth::ui {

namespace {
int legOfJack(int visibleJack) { return visibleJack == 1 ? 1 : 0; }
int legOfChannel(int raw) { return raw == 1 || raw == MacroOutletModule::kRightBase ? 1 : 0; }

const MacroPortRow* rowFor(const std::vector<MacroPortRow>& rows, const juce::String& uuid, int leg) {
    const MacroPortRow* single = nullptr;
    for (const auto& r : rows) {
        if (r.nodeUuid != uuid)
            continue;
        if (r.visibleJack == leg)
            return &r;
        if (r.visibleJack < 0)
            single = &r;
    }
    return single;
}

bool has(const std::vector<MacroPortRow>& rows, const juce::String& uuid) {
    return std::any_of(rows.begin(), rows.end(), [&](const auto& r) { return r.nodeUuid == uuid; });
}

bool sameRows(const std::vector<MacroPortRow>& a, const std::vector<MacroPortRow>& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const auto& x, const auto& y) {
               return x.nodeUuid == y.nodeUuid && x.visibleJack == y.visibleJack && x.jackPos == y.jackPos;
           });
}
} // namespace

MacroCardPortGlide::MacroCardPortGlide(juce::Component& card)
    : fade_(card) {
    fade_.onFrame = [this] {
        if (live_ && progress() >= 1.0f)
            live_ = false;
        if (onFrame)
            onFrame();
    };
}

juce::Point<float> MacroCardPortGlide::position(juce::Point<float> from, juce::Point<float> to) const {
    return reduced_ ? to : from + (to - from) * progress();
}

void MacroCardPortGlide::update(const std::vector<MacroPortRow>& rows, int cardHeight, bool animate) {
    if (animate && sameRows(rows_, rows)) {
        ports_.erase(live_ ? ports_.end() : ports_.begin(), ports_.end());
        rows_ = rows;
        toHeight_ = cardHeight;
        return;
    }
    auto before = drawnRows();
    const int shownHeight = height();
    ports_.clear();
    moves_.clear();
    leaving_.clear();
    live_ = false;
    rows_ = rows;
    toHeight_ = fromHeight_ = cardHeight;
    if (!animate)
        return;
    for (const auto& r : rows) {
        if (has(before, r.nodeUuid) || replaced(r.nodeUuid))
            continue;
        const auto was = std::find_if(before.begin(), before.end(), [&](const auto& o) {
            return o.isInput == r.isInput && o.kind == r.kind && o.order == r.order && !has(rows, o.nodeUuid);
        });
        if (was != before.end())
            ports_.push_back({was->nodeUuid, r.nodeUuid, was->nodeUid, r.nodeUid});
    }
    if (ports_.empty())
        return;
    fromHeight_ = shownHeight;
    reduced_ = prefersReducedMotion();
    arm(before);
    live_ = true;
    fade_.jumpTo(0.0f); // the first frame is drawn where things were
    fade_.fadeTo(1.0f, kMs, [](float t) { return easeOutCubic(t); });
}

// What is on screen: the last rows, each moved to where a running glide draws it. A Right jack still sliding into its
// joined row counts as a row of its own, so a second step takes it from there.
std::vector<MacroPortRow> MacroCardPortGlide::drawnRows() const {
    auto drawn = rows_;
    for (auto& r : drawn)
        r.jackPos = jack(r.nodeUuid, r.visibleJack, r.jackPos).roundToInt();
    for (const auto& ghost : ghosts()) {
        if (!ghost.dot)
            continue;
        for (const auto& p : ports_) {
            if (p.oldUuid != ghost.row.nodeUuid)
                continue;
            for (auto& r : drawn)
                if (r.nodeUuid == p.newUuid)
                    r.visibleJack = 0;
            auto right = ghost.row;
            right.nodeUuid = p.newUuid;
            right.nodeUid = p.newUid;
            right.jackPos = ghost.at.roundToInt();
            drawn.push_back(right);
        }
    }
    return drawn;
}

void MacroCardPortGlide::arm(const std::vector<MacroPortRow>& before) {
    const auto oldUuidFor = [this](const juce::String& uuid) {
        for (const auto& p : ports_)
            if (p.newUuid == uuid)
                return p.oldUuid;
        return uuid;
    };
    for (const auto& r : rows_) {
        const auto oldUuid = oldUuidFor(r.nodeUuid);
        const auto* was = rowFor(before, oldUuid, legOfJack(r.visibleJack));
        Row move{r, (was != nullptr ? was->jackPos : r.jackPos).toFloat(), std::nullopt, false};
        const bool madeByChange = r.visibleJack == 1 && was != nullptr && was->visibleJack < 0;
        if (was != nullptr && !madeByChange)
            move.fromName = was->name;
        move.changed = was == nullptr || madeByChange || was->jackPos != r.jackPos; // a renamed dot does not blink
        moves_.push_back(move);
        if (move.fromName.has_value() && *move.fromName != r.name)
            leaving_.push_back({*was, std::nullopt, was->jackPos.toFloat()});
    }
    for (const auto& p : ports_) {
        const auto* right = rowFor(before, p.oldUuid, 1);
        const auto* joined = rowFor(rows_, p.newUuid, 1);
        if (right != nullptr && right->visibleJack == 1 && joined != nullptr && joined->visibleJack < 0)
            leaving_.push_back({*right, joined->jackPos.toFloat(), right->jackPos.toFloat()});
    }
}

bool MacroCardPortGlide::replaced(const juce::String& newUuid) const {
    return std::any_of(ports_.begin(), ports_.end(), [&](const auto& p) { return p.newUuid == newUuid; });
}

bool MacroCardPortGlide::replacedAway(const juce::String& oldUuid) const {
    return std::any_of(ports_.begin(), ports_.end(), [&](const auto& p) { return p.oldUuid == oldUuid; });
}

int MacroCardPortGlide::height() const {
    if (!live_ || reduced_)
        return toHeight_;
    return juce::roundToInt((float)fromHeight_ + (float)(toHeight_ - fromHeight_) * progress());
}

const MacroCardPortGlide::Row* MacroCardPortGlide::find(const juce::String& uuid, int visibleJack) const {
    if (!live_)
        return nullptr;
    for (const auto& m : moves_)
        if (m.to.nodeUuid == uuid && m.to.visibleJack == visibleJack)
            return &m;
    return nullptr;
}

juce::Point<float> MacroCardPortGlide::jack(const juce::String& uuid, int visibleJack, juce::Point<int> laidOut) const {
    const auto* m = find(uuid, visibleJack);
    return m != nullptr ? position(m->from, laidOut.toFloat()) : laidOut.toFloat();
}

std::optional<juce::Point<float>> MacroCardPortGlide::cableEnd(uint32_t nodeUid, int rawChannel) const {
    if (!live_)
        return std::nullopt;
    const int leg = legOfChannel(rawChannel);
    for (const auto& l : leaving_)
        if (leg == 1 && l.into.has_value())
            for (const auto& p : ports_)
                if (p.newUid == nodeUid && p.oldUuid == l.was.nodeUuid)
                    return position(l.from, *l.into);
    for (const auto& m : moves_)
        if (m.to.nodeUid == nodeUid && (m.to.visibleJack < 0 || m.to.visibleJack == leg))
            return position(m.from, m.to.jackPos.toFloat());
    return std::nullopt;
}

bool MacroCardPortGlide::carriesRightLeg(uint32_t nodeUid, int rawChannel) const {
    if (!live_ || reduced_ || legOfChannel(rawChannel) != 1)
        return false;
    return std::any_of(ports_.begin(), ports_.end(), [&](const Port& p) {
        return p.newUid == nodeUid && std::any_of(leaving_.begin(), leaving_.end(), [&](const auto& l) {
                   return l.into.has_value() && l.was.nodeUuid == p.oldUuid;
               });
    });
}

bool MacroCardPortGlide::owns(uint32_t nodeUid) const {
    return live_ && std::any_of(ports_.begin(), ports_.end(),
                                [&](const auto& p) { return p.oldUid == nodeUid || p.newUid == nodeUid; });
}

uint32_t MacroCardPortGlide::newNodeFor(uint32_t nodeUid) const {
    for (const auto& p : ports_)
        if (p.oldUid == nodeUid)
            return p.newUid;
    return nodeUid;
}

float MacroCardPortGlide::dotAlpha(const juce::String& uuid, int visibleJack) const {
    const auto* m = find(uuid, visibleJack);
    return m != nullptr && reduced_ && m->changed ? progress() : 1.0f;
}

float MacroCardPortGlide::nameAlpha(const juce::String& uuid, int visibleJack) const {
    const auto* m = find(uuid, visibleJack);
    if (m == nullptr)
        return 1.0f;
    const bool newName = !m->fromName.has_value() || *m->fromName != m->to.name;
    return newName || (reduced_ && m->changed) ? progress() : 1.0f;
}

std::vector<MacroCardPortGlide::Ghost> MacroCardPortGlide::ghosts() const {
    std::vector<Ghost> out;
    if (!live_)
        return out;
    for (const auto& l : leaving_) {
        const auto at = l.into.has_value() && !reduced_ ? position(l.from, *l.into) : l.from;
        out.push_back({l.was, at, 1.0f - progress(), l.into.has_value()});
    }
    return out;
}

} // namespace synth::ui
