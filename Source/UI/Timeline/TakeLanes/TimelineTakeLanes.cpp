// Concern: TimelineTakeLanes (TimelineTakeLanes.h): the lanes' pools, their geometry and fold, and the focus and swipe
// commands. The model they edit is Timeline/TakeComp.h.
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"

#include "Timeline/TakeComp.h"
#include "UI/Timeline/TrackColour.h"
#include "UI/Timeline/TrackTakesButton.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

TimelineTakeLanes::Bodies::Bodies() {
    setComponentID("takeLaneBodies");
    setInterceptsMouseClicks(false, true);
}

void TimelineTakeLanes::Bodies::setOpen(bool open) {
    open_ = open;
    childrenChanged();
}

void TimelineTakeLanes::Bodies::childrenChanged() { setVisible(open_ && getNumChildComponents() > 0); }

TimelineTakeLanes::TimelineTakeLanes(TimelineViewState& viewState, juce::Component& headerParent)
    : viewState_(viewState)
    , headerParent_(headerParent)
    , bodies_(std::make_unique<Bodies>())
    , fold_(headerParent) {
    fold_.onFrame = [this] {
        if (onLayoutChanged)
            onLayoutChanged();
    };
}

TimelineTakeLanes::~TimelineTakeLanes() = default;

juce::Component& TimelineTakeLanes::getBodies() noexcept { return *bodies_; }

void TimelineTakeLanes::setBodiesOpen(bool open) { bodies_->setOpen(open); }

bool TimelineTakeLanes::hasTakes(synth::TrackId track) const {
    const auto* t = doc_ != nullptr ? doc_->getTrack(track) : nullptr;
    return t != nullptr && !t->takeSets.empty();
}

bool TimelineTakeLanes::holdsFocus(synth::TrackId track) const {
    for (const auto& key : rowsOf(track)) {
        if (const auto* body = bodyFor(track, std::get<1>(key), std::get<2>(key));
            body != nullptr && body->hasKeyboardFocus(false))
            return true;
        if (const auto* header = headerFor(track, std::get<1>(key), std::get<2>(key));
            header != nullptr && header->soloButtonHasFocus())
            return true;
    }
    return false;
}

int TimelineTakeLanes::laneCount(synth::TrackId track) const {
    const auto* t = doc_ != nullptr ? doc_->getTrack(track) : nullptr;
    int n = 0;
    if (t != nullptr)
        for (const auto& set : t->takeSets)
            n += (int)set.takes.size();
    return n;
}

std::vector<TimelineTakeLanes::Key> TimelineTakeLanes::rowsOf(synth::TrackId track) const {
    std::vector<Key> keys;
    const auto* t = doc_ != nullptr ? doc_->getTrack(track) : nullptr;
    if (t != nullptr)
        for (const auto& set : t->takeSets)
            for (int i = 0; i < (int)set.takes.size(); ++i)
                keys.emplace_back(track.value, set.id, i);
    return keys;
}

int TimelineTakeLanes::blockHeight(synth::TrackId track) const {
    const int rows = laneCount(track);
    if (rows == 0)
        return 0;
    return (int)std::lround((double)rows * kRowHeight * (double)fold_.openness(track));
}

std::vector<int> TimelineTakeLanes::extraHeights() const {
    std::vector<int> extras;
    if (doc_ != nullptr)
        for (const auto& t : doc_->getTracks())
            extras.push_back(blockHeight(t.id));
    return extras;
}

void TimelineTakeLanes::edit(const std::function<void()>& mutation) {
    if (performEdit)
        performEdit(mutation);
    else
        mutation();
}

void TimelineTakeLanes::makeLane(const Key& key) {
    Lane lane;
    lane.header = std::make_unique<TakeHeader>();
    lane.body = std::make_unique<TakeBody>(
        viewState_, [this] { return beatsPerBar ? beatsPerBar() : 4.0; }, [this] { return secondsPerBeatNow(); });
    const auto [trackValue, setId, take] = key;
    const synth::TrackId track{trackValue};
    lane.header->onPress = [body = lane.body.get()] { body->grabKeyboardFocus(); };
    lane.header->onSolo = [this, key] {
        toggleSolo(synth::TrackId{std::get<0>(key)}, std::get<1>(key), std::get<2>(key));
    };
    lane.header->onMakeSound = [this, track](juce::Component& chip) {
        if (onMakeSound)
            onMakeSound(track, chip);
    };
    lane.header->soloButton().onFocused = [this, key] {
        active_ = key;
        hasActive_ = true;
        if (onTrackFocused)
            onTrackFocused(synth::TrackId{std::get<0>(key)});
    };
    lane.body->onSwipe = [this, track, setId, take](double from, double to) { swipe(track, setId, take, from, to); };
    lane.body->onMoveFocus = [this, track](int dir) { moveFocus(track, dir); };
    lane.body->onFocused = [this, key] {
        active_ = key;
        hasActive_ = true;
        if (onTrackFocused)
            onTrackFocused(synth::TrackId{std::get<0>(key)});
    };
    lane.body->playheadBeat = [this] { return playheadBeat ? playheadBeat() : 0.0; };
    lane.body->paintWaveform = [this](juce::Graphics& g, const Clip& c, juce::Rectangle<int> r, juce::Colour col) {
        return paintWaveform ? paintWaveform(g, c, r, col) : false;
    };
    headerParent_.addChildComponent(*lane.header);
    bodies_->addChildComponent(*lane.body);
    lanes_[key] = std::move(lane);
}

void TimelineTakeLanes::refreshLane(const Key& key, const synth::Track& track, int trackIndex) {
    const auto [trackValue, setId, takeIndex] = key;
    const auto setAt = std::find_if(track.takeSets.begin(), track.takeSets.end(),
                                    [setId = setId](const TakeSet& s) { return s.id == setId; });
    auto& lane = lanes_[key];
    if (setAt == track.takeSets.end() || lane.body == nullptr)
        return;
    const auto& set = *setAt;
    const auto& take = set.takes[(size_t)takeIndex];
    TakeLaneModel model;
    model.take = take;
    model.colour = resolveTrackColour(track.colourArgb, trackIndex, track.muted);
    double playedBeats = 0.0;
    for (const auto& seg : set.comp)
        if (seg.take == takeIndex) {
            model.played.emplace_back(seg.startBeat, seg.endBeat);
            playedBeats += seg.endBeat - seg.startBeat;
        }
    const bool several = track.takeSets.size() > 1;
    const juce::String name = take.name.isNotEmpty() ? take.name
                              : several ? "Recording " + juce::String(setAt - track.takeSets.begin() + 1) + ", take " +
                                              juce::String(takeIndex + 1)
                                        : "Take " + juce::String(takeIndex + 1);
    const auto title = name + " of " + track.name + ", plays " + juce::String(playedBeats, 1) + " of " +
                       juce::String(take.lengthBeats, 1) + " beats";
    lane.body->setModel(model, title);
    lane.body->setTooltip(name + ": drag across it to play that stretch of this take in the composite (Enter swipes "
                                 "the highlighted bars, Left and Right move them, Up and Down change lane)");
    lane.header->setContent(name, name + " of " + track.name + ", label",
                            name + ": the composite plays " + juce::String(playedBeats, 1) + " of its " +
                                juce::String(take.lengthBeats, 1) + " beats",
                            model.colour, playedBeats > 0.0);
    auto shortcut = soloShortcutText ? soloShortcutText() : juce::String();
    if (shortcut.length() == 1)
        shortcut = juce::String::charToString(
            juce::CharacterFunctions::toUpperCase(shortcut[0])); // not-ui-text: one key cap letter, "T"
    auto make = makeSoundShortcutText ? makeSoundShortcutText() : juce::String();
    lane.header->setMakeSound(rowsOf(synth::TrackId{trackValue}).front() == key, "Make a sound from " + track.name,
                              "Make a sound" + (make.isNotEmpty() ? " (" + make + ")" : juce::String()));
    lane.header->setSolo(set.soloTake == takeIndex, "Solo " + name + " of " + track.name,
                         "Solo this take" + (shortcut.isNotEmpty() ? " (" + shortcut + ")" : juce::String()));
}

// Pools follow the doc: a cell and a row per take of every audio track that holds takes, gone with the take. The open
// state follows the track, and the fold is told where each track should end up.
void TimelineTakeLanes::sync(bool animate) {
    std::set<Key> wanted;
    std::map<std::int64_t, bool> collapsed;
    if (doc_ != nullptr) {
        const auto& tracks = doc_->getTracks();
        for (int i = 0; i < (int)tracks.size(); ++i) {
            const auto& track = tracks[(size_t)i];
            if (track.takeSets.empty())
                continue;
            for (const auto& key : rowsOf(track.id)) {
                wanted.insert(key);
                if (lanes_.count(key) == 0)
                    makeLane(key);
                refreshLane(key, track, i);
            }
            collapsed[track.id.value] = !isExpanded(track.id);
        }
    }
    for (auto it = lanes_.begin(); it != lanes_.end();) {
        if (wanted.count(it->first) == 0) {
            if (hasActive_ && active_ == it->first)
                hasActive_ = false;
            it = lanes_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = expanded_.begin(); it != expanded_.end();)
        it = collapsed.count(*it) == 0 ? expanded_.erase(it) : std::next(it);
    const bool moved = fold_.retarget(collapsed, animate);
    if (doc_ != nullptr)
        for (const auto& track : doc_->getTracks())
            syncTakesButton(track.id);
    if (moved && onLayoutChanged)
        onLayoutChanged();
}

void TimelineTakeLanes::setExpanded(synth::TrackId track, bool expanded) {
    if (!hasTakes(track) || isExpanded(track) == expanded)
        return;
    if (expanded)
        expanded_.insert(track.value);
    else
        expanded_.erase(track.value);
    sync(true);
}

bool TimelineTakeLanes::toggle(synth::TrackId track) {
    if (!hasTakes(track))
        return false;
    setExpanded(track, !isExpanded(track));
    return true;
}

// The track's Takes button follows the doc and the fold: shown only with takes, its count and words from the doc, lit
// as open as the lanes are.
void TimelineTakeLanes::syncTakesButton(synth::TrackId track) {
    const bool has = hasTakes(track);
    auto* button = takesButtonFor ? takesButtonFor(track, has) : nullptr;
    if (button == nullptr)
        return;
    button->setShown(has);
    if (!has)
        return;
    button->setTakes(laneCount(track), isExpanded(track), doc_->getTrack(track)->name,
                     toggleShortcutText ? toggleShortcutText() : juce::String());
    button->setLit(fold_.openness(track));
}

void TimelineTakeLanes::placeHeadersFor(synth::TrackId track, int firstY, int width, bool shown, float alpha) {
    syncTakesButton(track);
    const float open = fold_.openness(track);
    const int blockEnd = firstY + blockHeight(track);
    int y = firstY;
    for (const auto& key : rowsOf(track)) {
        auto& header = *lanes_[key].header;
        const int h = std::clamp(blockEnd - y, 0, kRowHeight);
        header.setVisible(shown && (isExpanded(track) || open > 0.0f));
        header.setAlpha(alpha * open);
        header.setBounds(0, y, width, h);
        y += kRowHeight;
    }
}

void TimelineTakeLanes::placeBodies(const TimelineRowLayout& layout) {
    if (doc_ == nullptr)
        return;
    const int scroll = (int)std::llround(viewState_.trackScrollY);
    const auto& tracks = doc_->getTracks();
    for (int i = 0; i < (int)tracks.size(); ++i) {
        const auto& track = tracks[(size_t)i];
        if (track.takeSets.empty())
            continue;
        const float open = fold_.openness(track.id);
        const bool shown = layout.trackRowHeight(i) > 0;
        const int top = layout.trackTop(i) + layout.trackRowHeight(i);
        const int blockEnd = layout.trackTop(i) + layout.trackRowHeight(i) + blockHeight(track.id);
        int y = top;
        for (const auto& key : rowsOf(track.id)) {
            auto& body = *lanes_[key].body;
            body.setVisible(shown && (isExpanded(track.id) || open > 0.0f));
            body.setAlpha(open);
            body.setBounds(0, y - scroll, bodies_->getWidth(), std::clamp(blockEnd - y, 0, kRowHeight));
            y += kRowHeight;
        }
    }
}

TakeBody* TimelineTakeLanes::bodyFor(synth::TrackId track, int setId, int take) const {
    const auto it = lanes_.find(Key{track.value, setId, take});
    return it == lanes_.end() ? nullptr : it->second.body.get();
}

TakeHeader* TimelineTakeLanes::headerFor(synth::TrackId track, int setId, int take) const {
    const auto it = lanes_.find(Key{track.value, setId, take});
    return it == lanes_.end() ? nullptr : it->second.header.get();
}

juce::Component* TimelineTakeLanes::focusStopOf(const Key& key) const {
    const auto it = lanes_.find(key);
    return it == lanes_.end() ? nullptr : it->second.body.get();
}

// Every lane is a stop, top to bottom. Closed lanes open first so the focus has somewhere to land; Up from the first
// lane returns to the track's header, and the bottom end stays put.
bool TimelineTakeLanes::moveFocus(synth::TrackId track, int direction) {
    if (!hasTakes(track))
        return false;
    std::vector<juce::Component*> stops;
    for (const auto& key : rowsOf(track))
        stops.push_back(focusStopOf(key));
    const auto* focused = juce::Component::getCurrentlyFocusedComponent();
    int at = -1;
    for (int i = 0; i < (int)stops.size(); ++i)
        if (stops[(size_t)i] != nullptr && stops[(size_t)i] == focused)
            at = i;
    if (!isExpanded(track) && direction > 0)
        setExpanded(track, true);
    if (!isExpanded(track))
        return true;
    if (direction < 0 && at == 0) {
        if (onFocusLeaveUp)
            onFocusLeaveUp(track);
        return true;
    }
    if (at < 0)
        at = direction > 0 ? -1 : (int)stops.size();
    const int next = std::clamp(at + (direction > 0 ? 1 : -1), 0, (int)stops.size() - 1);
    if (stops[(size_t)next] != nullptr)
        stops[(size_t)next]->grabKeyboardFocus();
    return true;
}

bool TimelineTakeLanes::swipe(synth::TrackId track, int setId, int take, double from, double to) {
    if (doc_ == nullptr)
        return false;
    bool changed = false;
    const double spb = secondsPerBeatNow();
    edit([&] { changed = synth::swipeTakeComp(*doc_, track, setId, from, to, take, spb); });
    return changed;
}

bool TimelineTakeLanes::compBarFromActiveLane() {
    if (!hasActive_)
        return false;
    const double bar = std::max(0.25, beatsPerBar ? beatsPerBar() : 4.0);
    const double at = playheadBeat ? playheadBeat() : 0.0;
    const double from = std::floor(at / bar) * bar;
    return swipe(synth::TrackId{std::get<0>(active_)}, std::get<1>(active_), std::get<2>(active_), from, from + bar);
}

bool TimelineTakeLanes::toggleSolo(synth::TrackId track, int setId, int take) {
    if (doc_ == nullptr)
        return false;
    bool changed = false;
    edit([&] { changed = synth::toggleSoloTake(*doc_, track, setId, take); });
    return changed;
}

bool TimelineTakeLanes::soloActiveTake() {
    if (!hasActive_)
        return false;
    return toggleSolo(synth::TrackId{std::get<0>(active_)}, std::get<1>(active_), std::get<2>(active_));
}

// The panel grows out of the first lane's chip; with the lanes folded away the chip is not there, so it grows out of
// the track's Takes button, which is what opens them.
bool TimelineTakeLanes::makeSound(synth::TrackId track) {
    if (!hasTakes(track) || onMakeSound == nullptr)
        return false;
    const auto it = lanes_.find(rowsOf(track).front());
    juce::Component* anchor = nullptr;
    if (isExpanded(track) && it != lanes_.end())
        anchor = &it->second.header->sparkButton();
    else if (takesButtonFor)
        anchor = takesButtonFor(track, false);
    if (anchor == nullptr)
        return false;
    onMakeSound(track, *anchor);
    return true;
}

bool TimelineTakeLanes::keepComposite(synth::TrackId track) {
    const auto* t = doc_ != nullptr ? doc_->getTrack(track) : nullptr;
    if (t == nullptr || t->takeSets.empty())
        return false;
    const int setId = t->takeSets.back().id;
    bool changed = false;
    edit([&] { changed = synth::keepTakeComposite(*doc_, track, setId); });
    return changed;
}

} // namespace synth::ui
