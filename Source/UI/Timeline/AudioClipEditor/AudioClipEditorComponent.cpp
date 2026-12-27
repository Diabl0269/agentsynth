// AudioClipEditorComponent: open and close, its mapping, the mouse and keys, and its answers as the handles' host.
// The test-mode probe is here too; painting and the screen-reader text are in AudioClipEditorPaint.cpp.

#include "AudioClipEditorComponent.h"
#include "Timeline/AudioClipEdgeDeclick.h"

#include "AudioClipEditorCutFade.h"
#include "AudioClipEditorSelection.h"
#include "AudioClipEditorViewport.h"
#include "ClipPitchField.h"
#include "ShortcutManager/ShortcutManager.h"
#include "TestMode/TestModeStateSource.h"
#include "Timeline/ClipPitch.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/PointerState.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"
#include "UI/Timeline/ToolCursors.h"
#include <algorithm>
#include <cmath>
#include <tuple>

namespace synth::ui {

// Test mode: a hidden child (id `audioClipEditorState`) reports `open`, `clip` (its name), `readout` (the header's
// gain and fade text, a live drag's values included), `handleReadout` (the pill a held handle shows), `dragging` and
// `focused` (the editor itself, or the name of the focused stop inside it), `selectionStart` and `selectionEnd` (beats,
// -1 without a selected part) and `strip` (whether its buttons are up).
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
        into.setProperty("pitch", c != nullptr ? synth::clipPitchText(c->pitchSemitones) : juce::String());
        into.setProperty("pitchBox", owner_.pitchBox_->getText());
        into.setProperty("handleReadout", owner_.handles_->readout());
        into.setProperty("dragging", owner_.handles_->isDragging());
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        into.setProperty("focused", focused == &owner_                                 ? juce::String("editor")
                                    : focused != nullptr && owner_.isParentOf(focused) ? focused->getTitle()
                                                                                       : juce::String());
        into.setProperty("pieces", (int)owner_.pieces().size());
        into.setProperty("pixelsPerBeat", owner_.view_.pixelsPerBeat);
        into.setProperty("firstBeat", owner_.view_.firstVisibleBeat);
        into.setProperty("fitted", owner_.viewport_->isFitted());
        into.setProperty("tool", juce::String(detail::toolCursorName(owner_.tool_)));
        int muted = 0;
        for (const auto id : owner_.pieces())
            muted += owner_.doc()->getClip(id)->muted ? 1 : 0;
        into.setProperty("mutedPieces", muted);
        into.setProperty("splitPreviewBeat", owner_.splitPreviewBeat_.value_or(-1.0));
        const auto part = owner_.selectedPart();
        into.setProperty("selectionStart", part.has_value() ? part->start : -1.0);
        into.setProperty("selectionEnd", part.has_value() ? part->end : -1.0);
        into.setProperty("strip", owner_.selection_->strip().isShown());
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
    setTooltip("Audio clip editor: drag across the waveform to select a part, then delete it, keep only it or split "
               "at its edges. The timeline's tools split, glue, erase and mute here too. Esc goes back to the clips");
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

    pitchBox_ = std::make_unique<ClipPitchField>();
    addChildComponent(*pitchBox_);
    pitchBox_->setComponentID("audioEditorPitchBox");
    pitchBox_->setTitle("Pitch of the clip, in semitones");
    pitchBox_->setDescription("Type semitones such as +3 or -1.5 and press Return; Up and Down step a semitone, Shift "
                              "with them ten cents. The speed does not change");
    pitchBox_->onApply = [this](double semitones) {
        if (clipId_.isValid())
            lane_.clipProcess().setPitch({clipId_}, semitones);
        syncPitchBox();
    };
    pitchBox_->onDone = [this] {
        if (isShowing())
            grabKeyboardFocus(); // typing is done: the editor's own keys work again
    };

    tabWalk_->setShortcuts([this] { return lane_.getShortcutManager(); });
    tabWalk_->watch(*pitchBox_); // a text box: Left/Right move its caret, so Alt+Left/Right step along the header
    wireSelection();
    tabWalk_->setStops([this] {
        auto stops = selection_->strip().stops();
        stops.push_back(&backButton_);
        stops.push_back(pitchBox_.get());
        return stops;
    });
    tabWalk_->setArrowRing([this] { return selection_->strip().stops(); });
    cutFade_ = std::make_unique<AudioClipEditorCutFade>(*this);
    wireViewport();
    attachStateProbe();
}

AudioClipEditorComponent::~AudioClipEditorComponent() = default;

const synth::Clip* AudioClipEditorComponent::clip() const {
    auto* d = doc();
    const auto* c = d != nullptr && clipId_.isValid() ? d->getClip(clipId_) : nullptr;
    return c != nullptr && !c->assetRef.isEmpty() ? c : nullptr;
}

synth::ClipEdgeRamps AudioClipEditorComponent::edgeRamps(const synth::Track& track, const synth::Clip& clip) {
    return lane_.clipEdgeRamps(track, clip);
}
synth::TimelineDoc* AudioClipEditorComponent::doc() const { return lane_.getTimelineDoc(); }
AppUndoManager* AudioClipEditorComponent::undoManager() const { return lane_.getUndoManager(); }

//==============================================================================
void AudioClipEditorComponent::openClip(synth::ClipId id) {
    handles_->cancel();
    stopEdgeScroll();
    selection_->reset();
    setSplitPreview(std::nullopt);
    clipId_ = {};
    hasPlayhead_ = false;
    auto* d = doc();
    const auto* c = d != nullptr ? d->getClip(id) : nullptr;
    if (c == nullptr || c->assetRef.isEmpty()) {
        repaint();
        return;
    }
    clipId_ = id;
    span_ = audiospan::opened(*d, d->getTrackForClip(id)->id, *c);
    currentStart_ = c->startBeat;
    known_ = pieces();
    tabWalk_->reset();
    handles_->syncGlide(); // the baseline an undo or redo glides from
    viewport_->open();
    syncCutFade(false);
    pitchBox_->setVisible(true);
    syncPitchBox();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    repaint();
}

void AudioClipEditorComponent::closeEditor() {
    handles_->cancel();
    stopEdgeScroll();
    viewport_->fit().stop();
    cutFade_->stop();
    selection_->reset();
    setSplitPreview(std::nullopt);
    pitchBox_->setVisible(false);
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

// A document change leaves the view where the user put it. The span only moves when its current piece left it (an undo
// of a trim or a move); with no piece left (a delete, an undo of the import) the editor closes, as the piano roll does.
void AudioClipEditorComponent::refreshFromDoc() {
    if (!clipId_.isValid())
        return;
    auto* d = doc();
    const auto next =
        d != nullptr ? audiospan::follow(*d, span_, clipId_, currentStart_, known_) : audiospan::Followed{};
    if (!next.current.isValid()) {
        requestClose();
        return;
    }
    const bool moved = !(next.span == span_);
    if (!(next.current == clipId_))
        handles_->cancel();
    clipId_ = next.current;
    span_ = next.span;
    currentStart_ = d->getClip(clipId_)->startBeat;
    known_ = pieces();
    if (moved) {
        selection_->clear(); // its beats were the old span's
        viewport_->resized();
    }
    selection_->relayout();
    handles_->syncGlide();
    syncCutFade(!moved);
    dropStaleSplitPreview();
    syncPitchBox();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    repaint();
}

void AudioClipEditorComponent::syncPitchBox() {
    juce::String keys;
    if (const auto* shortcuts = lane_.getShortcutManager())
        keys = " On the clip: " + shortcuts->getBinding("timelineClipPitchUp").getTextDescriptionWithIcons() + " / " +
               shortcuts->getBinding("timelineClipPitchDown").getTextDescriptionWithIcons() + " step a semitone.";
    pitchBox_->setTooltip("Pitch: type semitones and press Return, or step with Up / Down (Shift: ten cents)." + keys);
    if (const auto* c = clip())
        pitchBox_->showPitch(c->pitchSemitones);
}

// The label and the box at the right end of the header, the box centred in the strip.
juce::Rectangle<int> AudioClipEditorComponent::pitchSlot() const {
    return juce::Rectangle<int>(getWidth() - kPitchBoxWidth - kPitchLabelWidth - 6, 0,
                                kPitchBoxWidth + kPitchLabelWidth, kToolbarHeight);
}

std::vector<synth::ClipId> AudioClipEditorComponent::pieces() const {
    const auto* d = doc();
    return d != nullptr && isOpen() ? audiospan::piecesIn(*d, span_) : std::vector<synth::ClipId>{};
}

void AudioClipEditorComponent::setRulerBandHeight(int heightPx) {
    if (rulerBandHeight_ == heightPx)
        return;
    rulerBandHeight_ = std::max(0, heightPx);
    repaint();
}

void AudioClipEditorComponent::resized() {
    backButton_.setBounds(clipsBackChipBounds(kToolbarHeight));
    if (isOpen()) {
        viewport_->resized();
        selection_->relayout();
    }
    pitchBox_->setBounds(pitchSlot().withTrimmedLeft(kPitchLabelWidth).reduced(0, 2));
}

juce::Rectangle<int> AudioClipEditorComponent::boundsFor(const synth::Clip& c) const {
    const int x0 = (int)std::lround(beatToX(c.startBeat));
    const int x1 = (int)std::lround(beatToX(c.startBeat + c.lengthBeats));
    const int top = canvasTop() + kBodyPad;
    return {x0, top, std::max(1, x1 - x0), std::max(1, getHeight() - kBodyPad - top)};
}

juce::Rectangle<int> AudioClipEditorComponent::pieceBounds(synth::ClipId id) const {
    const auto* d = doc();
    const auto* c = d != nullptr && isOpen() ? d->getClip(id) : nullptr;
    const auto* track = c != nullptr ? d->getTrackForClip(id) : nullptr;
    if (track == nullptr || c->assetRef.isEmpty() || track->id.value != span_.track.value ||
        !audiospan::holds(span_, *c) ||
        std::find(span_.outsiders.begin(), span_.outsiders.end(), id) != span_.outsiders.end())
        return {};
    return boundsFor(*c);
}

juce::Rectangle<int> AudioClipEditorComponent::clipBodyBounds() const { return pieceBounds(clipId_); }

//==============================================================================
// ---- The handles' host ----
double AudioClipEditorComponent::snappedBeatAtX(int x) const {
    // A drag past the window stops at the view's edge, so what it moves stays on screen while the view scrolls.
    const double raw = view_.xToBeat((double)(std::clamp(x, 0, std::max(0, getWidth())) - kGutter));
    return timelineView_.snapBeat(raw, beatsPerBarFor(transport_));
}

// Only the current piece; the piece under the pointer joins it (clipUnder). None on a frozen track.
std::vector<synth::ClipId> AudioClipEditorComponent::clipsWithHandles() const {
    return takesHandles(clipId_) ? std::vector<synth::ClipId>{clipId_} : std::vector<synth::ClipId>{};
}

synth::ClipId AudioClipEditorComponent::clipUnder(juce::Point<int> pos) const {
    const auto id = tool_ == EditTool::Select ? pieceAt(pos) : synth::ClipId{};
    return takesHandles(id) ? id : synth::ClipId{};
}

bool AudioClipEditorComponent::takesHandles(synth::ClipId id) const {
    const auto* d = doc();
    const auto* track = d != nullptr && id.isValid() ? d->getTrackForClip(id) : nullptr;
    return track != nullptr && !track->freeze.active();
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
void AudioClipEditorComponent::mouseDrag(const juce::MouseEvent& e) {
    if (handles_->isDragging())
        handles_->drag(e);
    else if (selection_->isDragging())
        selection_->dragTo(selectionBeatAtX(e.x));
    else
        return;
    trackEdgeDrag(e);
}

void AudioClipEditorComponent::mouseUp(const juce::MouseEvent& e) {
    stopEdgeScroll();
    handles_->hoverAt(e.getPosition());
    if (handles_->isDragging())
        handles_->release();
    selection_->release();
}

void AudioClipEditorComponent::mouseDoubleClick(const juce::MouseEvent& e) { handles_->doubleClick(e); }

void AudioClipEditorComponent::mouseMove(const juce::MouseEvent& e) {
    handles_->hoverAt(e.getPosition()); // before the cursor, which asks what the hovered piece offers
    updateCursor(e.getPosition());
    updateSplitPreview(e.getPosition());
}

juce::String AudioClipEditorComponent::getTooltip() {
    const auto tip = tool_ == EditTool::Select ? handles_->tooltipAt(pointerIn(*this)) : juce::String();
    return tip.isNotEmpty() ? tip : juce::SettableTooltipClient::getTooltip();
}

// Escape cancels a live drag first (nothing is committed), then clears the selected part, then closes. The handles'
// nudge keys are the lane's own rebindable actions on the open clip. From the strip and the back chip only Escape and
// the selection's keys act here (Return is the button's own); Delete is used up, so it never reaches the hidden lanes.
bool AudioClipEditorComponent::keyPressed(const juce::KeyPress& key) {
    if (!isOpen())
        return false;
    if (key == juce::KeyPress::escapeKey) {
        if (handles_->isDragging()) {
            stopEdgeScroll();
            handles_->cancel();
        } else if (selection_->cancelDrag())
            stopEdgeScroll();
        else if (selection_->part().has_value())
            selection_->clear();
        else
            requestClose();
        return true;
    }
    if (handleSelectionKey(key))
        return true;
    if (tabWalk_->focusedStop() != nullptr)
        return key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey;
    // The pitch keys act on the open clip itself, whatever the lane has selected.
    for (const auto& [action, fallback, delta] :
         {std::tuple{clipprocess::kPitchUpActionId, clipprocess::kPitchUpFallback, 1.0},
          std::tuple{clipprocess::kPitchDownActionId, clipprocess::kPitchDownFallback, -1.0}}) {
        if (keyMatches(key, action, fallback)) {
            lane_.clipProcess().nudgePitch({clipId_}, delta);
            syncPitchBox();
            return true;
        }
    }
    if (viewport_->handleKey(key, lane_.getShortcutManager()) || handlePieceKey(key))
        return true;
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
    if (std::isfinite(absoluteBeat) && isOpen() && !dragScrolls()) // a drag moves the view itself
        viewport_->playheadMoved(absoluteBeat);                    // before the strips: it may move the view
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
