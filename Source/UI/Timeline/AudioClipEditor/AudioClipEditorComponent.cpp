// AudioClipEditorComponent: open and close, its mapping, the mouse and keys, and its answers as the handles' host.
// The test-mode probe is here too; painting and the screen-reader text are in AudioClipEditorPaint.cpp.

#include "AudioClipEditorComponent.h"

#include "ShortcutManager/ShortcutManager.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/PointerState.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

// Test mode: a hidden child (id `audioClipEditorState`) reports `open`, `clip` (its name), `readout` (the header's
// gain and fade text, a live drag's values included), `handleReadout` (the pill a held handle shows), `dragging` and
// `focused` (the editor itself, or the name of the focused stop inside it).
class AudioClipEditorComponent::StateProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit StateProbe(const AudioClipEditorComponent& owner)
        : owner_(owner) {
        setComponentID("audioClipEditorState");
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }
    void addTestModeState(juce::DynamicObject& into) const override {
        const auto* c = owner_.clip();
        into.setProperty("open", owner_.isOpen());
        into.setProperty("clip", c != nullptr ? c->name : juce::String());
        into.setProperty("readout", owner_.headerReadout());
        into.setProperty("handleReadout", owner_.handles_->readout());
        into.setProperty("dragging", owner_.handles_->isDragging());
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        into.setProperty("focused", focused == &owner_                                 ? juce::String("editor")
                                    : focused != nullptr && owner_.isParentOf(focused) ? focused->getTitle()
                                                                                       : juce::String());
    }

private:
    const AudioClipEditorComponent& owner_;
};

void AudioClipEditorComponent::attachStateProbe() {
    stateProbe_ = std::make_unique<StateProbe>(*this);
    addChildComponent(*stateProbe_);
    stateProbe_->setBounds(0, 0, 1, 1);
}

AudioClipEditorComponent::AudioClipEditorComponent(TimelineClipLaneArea& lane, const TimelineViewState& timelineView)
    : lane_(lane)
    , timelineView_(timelineView) {
    tabWalk_ = std::make_unique<EditorTabWalk>(*this);
    setComponentID("audioClipEditor");
    setTitle("Audio clip editor");
    setTooltip("Audio clip editor: drag the handles on the clip's top edge to set its fade in, gain and fade out. "
               "Esc goes back to the clips");
    setWantsKeyboardFocus(true);
    setOpaque(true);

    addAndMakeVisible(backButton_);
    backButton_.setComponentID("audioEditorBackChip");
    backButton_.onClick = [this] { requestClose(); };

    // The same handles as the lane, larger, with anchors of their own: the lane's stay in the hidden lane.
    handles_ = std::make_unique<ClipFadeGainHandles>(
        static_cast<ClipFadeGainHandles::Host&>(*this), kHandleSize,
        std::array<const char*, 5>{"audioEditorHandleFadeIn", "audioEditorHandleFadeOut", "audioEditorHandleGain",
                                   "audioEditorHandleCurveIn", "audioEditorHandleCurveOut"});
    handles_->addAnchors();

    tabWalk_->setShortcuts([this] { return lane_.getShortcutManager(); });
    tabWalk_->setStops([this] { return std::vector<juce::Component*>{&backButton_}; });
    attachStateProbe();
}

AudioClipEditorComponent::~AudioClipEditorComponent() = default;

const synth::Clip* AudioClipEditorComponent::clip() const {
    auto* d = doc();
    const auto* c = d != nullptr && clipId_.isValid() ? d->getClip(clipId_) : nullptr;
    return c != nullptr && !c->assetRef.isEmpty() ? c : nullptr;
}

synth::TimelineDoc* AudioClipEditorComponent::doc() const { return lane_.getTimelineDoc(); }
AppUndoManager* AudioClipEditorComponent::undoManager() const { return lane_.getUndoManager(); }

//==============================================================================
void AudioClipEditorComponent::openClip(synth::ClipId id) {
    handles_->cancel();
    clipId_ = {};
    hasPlayhead_ = false;
    auto* d = doc();
    const auto* c = d != nullptr ? d->getClip(id) : nullptr;
    if (c == nullptr || c->assetRef.isEmpty()) {
        repaint();
        return;
    }
    clipId_ = id;
    tabWalk_->reset();
    fitViewToClip();
    handles_->syncGlide(); // an undo or redo of the fades or gain glides to the restored values
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    repaint();
}

void AudioClipEditorComponent::closeEditor() {
    handles_->cancel();
    clipId_ = {};
    hasPlayhead_ = false;
    repaint();
}

void AudioClipEditorComponent::requestClose() {
    if (onAboutToClose)
        onAboutToClose();
    closeEditor();
    if (onCloseRequested)
        onCloseRequested();
}

// The clip moved, changed length or lost its audio: the view fits it again, and a clip that is gone closes the editor
// (an undo of the import, a delete from elsewhere), as the piano roll does.
void AudioClipEditorComponent::refreshFromDoc() {
    if (!clipId_.isValid())
        return;
    if (clip() == nullptr) {
        requestClose();
        return;
    }
    fitViewToClip();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    repaint();
}

// The whole clip across the width, its start kGutter in from the left edge. No zoom or scroll of its own yet: an
// audio clip's handles act on its edges, and both edges are always in view this way.
void AudioClipEditorComponent::fitViewToClip() {
    const auto* c = clip();
    if (c == nullptr)
        return;
    const double width = std::max(1.0, (double)(getWidth() - kGutter - kRightPad));
    const double ppb = c->lengthBeats > 0.0 ? width / c->lengthBeats : view_.pixelsPerBeat;
    const bool changed = ppb != view_.pixelsPerBeat || c->startBeat != view_.firstVisibleBeat;
    view_.pixelsPerBeat = ppb; // its own mapping, not clamped to the lanes' zoom range
    view_.firstVisibleBeat = c->startBeat;
    if (changed && onHorizontalViewChanged)
        onHorizontalViewChanged();
}

void AudioClipEditorComponent::setRulerBandHeight(int heightPx) {
    if (rulerBandHeight_ == heightPx)
        return;
    rulerBandHeight_ = std::max(0, heightPx);
    repaint();
}

void AudioClipEditorComponent::resized() {
    backButton_.setBounds(clipsBackChipBounds(kToolbarHeight));
    fitViewToClip();
}

juce::Rectangle<int> AudioClipEditorComponent::clipBodyBounds() const {
    const auto* c = clip();
    if (c == nullptr)
        return {};
    const int x0 = (int)std::lround(beatToX(c->startBeat));
    const int x1 = (int)std::lround(beatToX(c->startBeat + c->lengthBeats));
    const int top = canvasTop() + kBodyPad;
    return {x0, top, std::max(1, x1 - x0), std::max(1, getHeight() - kBodyPad - top)};
}

//==============================================================================
// ---- The handles' host ----
double AudioClipEditorComponent::snappedBeatAtX(int x) const {
    const double raw = view_.xToBeat((double)(x - kGutter));
    return timelineView_.snapBeat(raw, beatsPerBarFor(transport_));
}

std::vector<synth::ClipId> AudioClipEditorComponent::clipsWithHandles() const {
    return clip() != nullptr ? std::vector<synth::ClipId>{clipId_} : std::vector<synth::ClipId>{};
}

juce::Rectangle<int> AudioClipEditorComponent::clipRect(synth::ClipId id) const {
    return id == clipId_ ? clipBodyBounds() : juce::Rectangle<int>{};
}

bool AudioClipEditorComponent::keyMatches(const juce::KeyPress& key, const char* action,
                                          const juce::KeyPress& fallback) const {
    const auto* shortcuts = lane_.getShortcutManager();
    if (shortcuts == nullptr)
        return key == fallback;
    return ShortcutManager::keyPressMatches(shortcuts->getBinding(action), key);
}

// One grid division, the step the lane's nudge keys take: the chosen division even with snap off.
double AudioClipEditorComponent::keyStepBeats() const {
    const double step = timelineView_.divisionBeatsRaw(beatsPerBarFor(transport_));
    return step > 0.0 ? step : 1.0;
}

//==============================================================================
// ---- Mouse and keys ----
void AudioClipEditorComponent::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    handles_->press(e);
}

void AudioClipEditorComponent::mouseDrag(const juce::MouseEvent& e) {
    if (handles_->isDragging())
        handles_->drag(e);
}

void AudioClipEditorComponent::mouseUp(const juce::MouseEvent&) {
    if (handles_->isDragging())
        handles_->release();
}

void AudioClipEditorComponent::mouseDoubleClick(const juce::MouseEvent& e) { handles_->doubleClick(e); }

void AudioClipEditorComponent::mouseMove(const juce::MouseEvent& e) {
    if (!handles_->setCursorAt(e.getPosition()))
        setMouseCursor(juce::MouseCursor::NormalCursor);
}

juce::String AudioClipEditorComponent::getTooltip() {
    const auto tip = handles_->tooltipAt(pointerIn(*this));
    return tip.isNotEmpty() ? tip : juce::SettableTooltipClient::getTooltip();
}

// Escape cancels a handle drag first (nothing is committed), then closes. The handles' nudge keys are the lane's own
// rebindable actions on the open clip. From the back chip only Escape reaches here; its Return is its own.
bool AudioClipEditorComponent::keyPressed(const juce::KeyPress& key) {
    if (!isOpen())
        return false;
    if (key == juce::KeyPress::escapeKey) {
        if (handles_->isDragging())
            handles_->cancel();
        else
            requestClose();
        return true;
    }
    if (tabWalk_->focusedStop() != nullptr)
        return false;
    if (handles_->handleKey(key)) {
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
        return true;
    }
    return false;
}

void AudioClipEditorComponent::focusGained(FocusChangeType) { repaint(); }

void AudioClipEditorComponent::focusLost(FocusChangeType) {
    if (tabWalk_ != nullptr)
        tabWalk_->reset();
    repaint();
}

//==============================================================================
// ---- Local playhead: the overlay hands over the beat, this editor draws the line at its own x ----
juce::Rectangle<int> AudioClipEditorComponent::playheadStrip() const {
    const int x = (int)std::lround(std::clamp(beatToX(playheadBeat_), -1.0e6, 1.0e6));
    return {x - TimelinePlayheadOverlay::kStripHalfWidth, canvasTop(), 2 * TimelinePlayheadOverlay::kStripHalfWidth + 1,
            std::max(0, getHeight() - canvasTop())};
}

void AudioClipEditorComponent::setPlayheadBeat(double absoluteBeat) {
    if (!std::isfinite(absoluteBeat) || (hasPlayhead_ && absoluteBeat == playheadBeat_))
        return;
    const auto before = playheadStrip();
    const bool had = hasPlayhead_;
    playheadBeat_ = absoluteBeat;
    hasPlayhead_ = true;
    const auto after = playheadStrip();
    if (had && before == after)
        return;
    if (had)
        repaint(before);
    repaint(after);
}

} // namespace synth::ui
