// DrumMachineComponent: a drum's own length and swing (Clip::drumRows). This unit reads and edits them, keeps what is
// shown in step with them (the ghost repeats past a drum's end fade in, its end edge slides), and handles the
// Alt+arrow length actions. The end edge's drawing and drag are DrumMachineEdges.cpp; the row menu is
// DrumMachineRowMenu.cpp. docs/timeline/drum-machine.md#per-drum-length-and-swing.

#include "DrumMachineComponent.h"
#include "UI/Layout/EditorTabWalk.h"

#include "ShortcutManager/ShortcutManager.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

struct LengthAction {
    const char* id;
    int key;
    int modifiers;
    int direction; // -1 shorter, +1 longer
    bool byBar;
};

constexpr int kAlt = juce::ModifierKeys::altModifier;
constexpr int kAltShift = juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier;
// The bar versions come first: Alt+Shift+Left must not be taken for Alt+Left.
const LengthAction kLengthActions[] = {
    {"drumMachineRowShorterBar", juce::KeyPress::leftKey, kAltShift, -1, true},
    {"drumMachineRowLongerBar", juce::KeyPress::rightKey, kAltShift, 1, true},
    {"drumMachineRowShorter", juce::KeyPress::leftKey, kAlt, -1, false},
    {"drumMachineRowLonger", juce::KeyPress::rightKey, kAlt, 1, false},
};
} // namespace

//==============================================================================
// What the clip stores for a drum, and what is in effect, in steps of the grid on screen: a length set on another grid
// keeps its time, so it can end between two steps. One at or past the clip's end changes nothing (the snapshot repeats
// only a pattern shorter than the clip), so it reads as "follows the clip".
double DrumMachineComponent::rawRowLength(int pitch) const {
    const auto* c = clip();
    if (c == nullptr)
        return 0.0;
    const auto it = std::find_if(c->drumRows.begin(), c->drumRows.end(),
                                 [pitch](const synth::Clip::DrumRow& row) { return row.pitch == pitch; });
    return it == c->drumRows.end() ? 0.0 : it->lengthSteps * ownStepBeats(it->lengthStep) / getStepBeats();
}

double DrumMachineComponent::storedRowLength(int pitch) const {
    const auto* c = clip();
    const double raw = rawRowLength(pitch);
    return c != nullptr && raw * getStepBeats() < c->lengthBeats - drumgrid::kBeatEpsilon ? raw : 0.0;
}

double DrumMachineComponent::shownRowLength(int pitch) const {
    const auto preview = rowPreview_.find(pitch);
    return preview != rowPreview_.end() ? static_cast<double>(preview->second) : storedRowLength(pitch);
}

int DrumMachineComponent::getRowLength(int pitch) const {
    return static_cast<int>(std::ceil(shownRowLength(pitch) - drumgrid::kBeatEpsilon));
}

bool DrumMachineComponent::hasRowSwing(int pitch) const {
    const auto* c = clip();
    if (c == nullptr)
        return false;
    return std::any_of(c->drumRows.begin(), c->drumRows.end(),
                       [pitch](const synth::Clip::DrumRow& row) { return row.pitch == pitch && row.swing >= 0.0; });
}

double DrumMachineComponent::getRowSwing(int pitch) const {
    const auto* c = clip();
    if (c == nullptr)
        return synth::Clip::kStraightSwing;
    for (const auto& row : c->drumRows)
        if (row.pitch == pitch && row.swing >= 0.0)
            return row.swing;
    return c->swing;
}

int DrumMachineComponent::ghostSourceStep(int row, int step) const {
    const int pitch = getLanePitch(row);
    return pitch < 0 ? -1 : repeatedStep(pitch, step);
}

// The step a cell past the drum's end repeats, else -1. With an end between two steps the repeats sit off the cells, so
// it is the one playing when the cell starts.
int DrumMachineComponent::repeatedStep(int pitch, int step) const {
    const double length = shownRowLength(pitch);
    if (length <= 0.0 || step < getRowLength(pitch))
        return -1;
    const double pass = std::floor(step / length + drumgrid::kBeatEpsilon);
    return static_cast<int>(std::floor(std::max(0.0, step - pass * length) + drumgrid::kBeatEpsilon));
}

//==============================================================================
// Edits: each is ONE undo step through the TimelineDoc mutators.
void DrumMachineComponent::setRowLength(int pitch, int steps) {
    if (clip() == nullptr || pitch < 0 || pitch > 127 || !synth::Clip::isValidRowLength(steps) ||
        std::abs(rawRowLength(pitch) - steps) < drumgrid::kBeatEpsilon)
        return;
    const auto id = clipId_;
    record([this, id, pitch, steps] { doc_->setClipRowLength(id, pitch, steps); });
    refreshFromDoc();
}

void DrumMachineComponent::setRowSwing(int pitch, double swing) {
    if (clip() == nullptr || pitch < 0 || pitch > 127 || !std::isfinite(swing))
        return;
    swing = swing < 0.0 ? -1.0 : swing;
    if (swing >= 0.0 && !synth::Clip::isValidSwing(swing))
        return;
    if (hasRowSwing(pitch) ? std::abs(getRowSwing(pitch) - swing) < 1.0e-9 : swing < 0.0)
        return;
    const auto id = clipId_;
    record([this, id, pitch, swing] { doc_->setClipRowSwing(id, pitch, swing); });
    refreshFromDoc();
}

void DrumMachineComponent::resetRow(int pitch) {
    if (clip() == nullptr || (rawRowLength(pitch) <= 0.0 && !hasRowSwing(pitch)))
        return;
    const auto id = clipId_;
    record([this, id, pitch] {
        doc_->setClipRowLength(id, pitch, 0);
        doc_->setClipRowSwing(id, pitch, -1.0);
    });
    refreshFromDoc();
}

// The Alt+arrow actions. The drum's end moves by `deltaSteps` inside 1 to the clip's step count; reaching the clip's
// end clears the length, since a drum as long as the clip has no length of its own. An end between two steps moves to
// the next step that way first.
bool DrumMachineComponent::changeRowLength(int pitch, int deltaSteps) {
    const int steps = getStepCount();
    if (clip() == nullptr || pitch < 0 || steps < 2)
        return false;
    const double stored = storedRowLength(pitch);
    const double edge = stored > 0.0 ? stored : steps;
    const int from = static_cast<int>(deltaSteps > 0 ? std::floor(edge + drumgrid::kBeatEpsilon)
                                                     : std::ceil(edge - drumgrid::kBeatEpsilon));
    const int target = juce::jlimit(1, steps, from + deltaSteps);
    const int next = target >= steps ? 0 : std::min(target, synth::Clip::kMaxRowLengthSteps);
    if (std::abs(target - edge) < drumgrid::kBeatEpsilon ||
        std::abs(next - rawRowLength(pitch)) < drumgrid::kBeatEpsilon)
        return false;
    setRowLength(pitch, next);
    const auto name = drumLaneFor(kitRows(), pitch).name;
    announce(next > 0 ? name + " length " + juce::String(next) + (next == 1 ? " step" : " steps")
                      : name + " follows the clip's length");
    return true;
}

// The row the keyboard means: the one whose name button has focus, else the grid's focused row.
int DrumMachineComponent::keyboardRowPitch() const {
    const auto ref = labels_.controlOf(tabWalk_->currentFocus());
    return ref.has_value() ? ref->pitch : getLanePitch(focus_.row);
}

bool DrumMachineComponent::isRowLengthKey(const juce::KeyPress& key) const {
    return std::any_of(std::begin(kLengthActions), std::end(kLengthActions), [&](const auto& action) {
        return matchesAction(key, action.id, juce::KeyPress(action.key, juce::ModifierKeys(action.modifiers), 0));
    });
}

bool DrumMachineComponent::handleRowLengthKey(const juce::KeyPress& key) {
    for (const auto& action : kLengthActions) {
        if (!matchesAction(key, action.id, juce::KeyPress(action.key, juce::ModifierKeys(action.modifiers), 0)))
            continue;
        const int pitch = keyboardRowPitch();
        if (pitch >= 0)
            changeRowLength(pitch, action.direction * (action.byBar ? wholeStepsPerBar() : 1));
        return true;
    }
    return false;
}

//==============================================================================
// Showing it. `shownEnds_` is each drum's end as last drawn, in beats so another grid leaves it where it is.
// When one changes, the cells that just became ghosts
// fade in and the end edge slides to its new place (Reduce Motion: the fade only, the edge jumps; Animations Off or off
// screen: both land at once). A drag's own preview moves the edge by hand, so it never slides.
void DrumMachineComponent::syncRowLengths(bool animate) {
    const bool moving = animate && motionAllowed();
    const double stepLen = getStepBeats();
    const double clipEnd = getStepCount() * stepLen;
    bool rebased = false, slid = false;
    for (const auto& slot : slots_) {
        const int pitch = slot.lane.pitch;
        const double now = shownRowLength(pitch) * stepLen;
        const auto found = shownEnds_.find(pitch);
        if (found == shownEnds_.end()) {
            shownEnds_[pitch] = now;
            continue;
        }
        const double was = found->second;
        if (std::abs(was - now) < drumgrid::kBeatEpsilon)
            continue;
        const double from = shownRowEndBeats(pitch);
        found->second = now;
        const double oldEdge = was > 0.0 ? was : clipEnd;
        if (!moving) {
            slides_.erase(pitch);
            continue;
        }
        if (now > 0.0 && now < oldEdge) {
            for (int s = getRowLength(pitch); s * stepLen < oldEdge - drumgrid::kBeatEpsilon; ++s)
                ghostFades_[drumgrid::cellKey(pitch, s)] = nowMs();
            startMotionClock();
        }
        if (rowPreview_.count(pitch) > 0 || prefersReducedMotion()) {
            slides_.erase(pitch);
            continue;
        }
        if (!rebased) {
            for (auto& [other, slide] : slides_)
                slide.from += (slide.to - slide.from) * static_cast<double>(slideT_);
            slideT_ = 0.0f;
            rebased = true;
        }
        slides_[pitch] = {from, now > 0.0 ? now : clipEnd};
        slid = true;
    }
    if (slid)
        startEdgeSlide();
    repaint(gridRegion());
}

// Every state of the drum lengths on screen: a new clip, or none, starts from nothing.
void DrumMachineComponent::clearRowLengthState() {
    rowPreview_.clear();
    shownEnds_.clear();
    slides_.clear();
    slideT_ = 1.0f;
    ghostFades_.clear();
    hoverEdgeRow_ = -1;
    edgeAnim_.stop(vblank_);
    setMouseCursor(juce::MouseCursor::NormalCursor);
}

void DrumMachineComponent::startEdgeSlide() {
    edgeAnim_.start(
        vblank_, motionMs(kRowMotionMs, kReducedMotionMs), easeOutCubic,
        [this](float t) {
            slideT_ = t;
            repaint(gridRegion());
        },
        [this] {
            slides_.clear();
            slideT_ = 1.0f;
            repaint(gridRegion());
        });
}

// Where a drum's end is drawn: its length (the clip's step count when it has none), or between two while it slides.
double DrumMachineComponent::shownRowEndBeats(int pitch) const {
    const auto slide = slides_.find(pitch);
    if (slide != slides_.end())
        return slide->second.from + (slide->second.to - slide->second.from) * static_cast<double>(slideT_);
    const auto shown = shownEnds_.find(pitch);
    const double end = shown != shownEnds_.end() ? shown->second : shownRowLength(pitch) * getStepBeats();
    return end > 0.0 ? end : getStepCount() * getStepBeats();
}

double DrumMachineComponent::displayedEdge(int pitch) const { return shownRowEndBeats(pitch) / getStepBeats(); }

double DrumMachineComponent::getEdgePosition(int pitch) const { return displayedEdge(pitch); }

float DrumMachineComponent::ghostFadeAt(drumgrid::CellKey key) const {
    const auto it = ghostFades_.find(key);
    if (it == ghostFades_.end())
        return 1.0f;
    const double duration = motionMs(kHitMotionMs, kReducedMotionMs);
    return juce::jlimit(0.0f, 1.0f, static_cast<float>((nowMs() - it->second) / duration));
}

bool DrumMachineComponent::isGhostFadeActive(int row, int step) const {
    return slotIndexForRow(row) >= 0 && ghostFades_.count(drumgrid::cellKey(slots_[(size_t)row].lane.pitch, step)) > 0;
}

// What a screen reader adds to a row's name: ", length, 12 steps, swing 40%" for what is set.
juce::String DrumMachineComponent::describeRowSettings(int pitch) const {
    juce::String text;
    if (const double length = shownRowLength(pitch); length > 0.0) {
        const auto count = drumgrid::stepCountText(length);
        text += ", length, " + count + (count == "1" ? " step" : " steps");
    }
    if (hasRowSwing(pitch))
        text += ", swing " + juce::String(juce::roundToInt(swingToPercent(getRowSwing(pitch)))) + "%";
    return text;
}

} // namespace synth::ui
