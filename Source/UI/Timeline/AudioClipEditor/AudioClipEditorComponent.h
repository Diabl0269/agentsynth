#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/ClipEditorHeader.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorSpan.h"
#include "UI/Timeline/EditTool.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"
#include "UI/Timeline/TimelinePlayheadOverlay.h"
#include "UI/Timeline/TimelineViewState.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

namespace synth {
class TransportService;
}

// AudioClipEditorComponent: the editor an audio clip opens in, like the piano roll for a MIDI clip.
// TimelinePanelComponent swaps it in for the clip lanes (the roll's rect and cross-fade). It shows the clip's waveform
// across its width, drawn by the lane's own painter, with the lane's fade in, fade out and gain handles at a larger
// size; docs/timeline/clips.md "The audio clip editor". Message thread only.
namespace synth::ui {

class TimelineClipLaneArea;
class EditorTabWalk;
class AudioClipEditorViewport;
class AudioClipEditorCutFade;
class AudioClipEditorSelection;
class EdgeScrollTimer;
class ClipPitchField;

class AudioClipEditorComponent
    : public juce::Component
    , public juce::SettableTooltipClient
    , public TimelinePlayheadOverlay::LocalPlayheadClient
    , public KeyboardContextMenuProvider
    , private ClipFadeGainHandles::Host {
public:
    static constexpr int kToolbarHeight = 20; // the piano roll's, so the ruler sits at the same height
    static constexpr int kGutter = 16;        // left of the clip start, so the fade in handle is clear of the edge
    static constexpr int kRightPad = 16;
    static constexpr int kBodyPad = 8; // above and below the waveform
    static constexpr int kHandleSize = 14;
    static constexpr int kPitchLabelWidth = 34; // "Pitch", then the box, at the right end of the header
    static constexpr int kPitchBoxWidth = 64;

    // `lane` supplies the document, undo, keys and waveform painter; `timelineView` the snap setting. Both outlive
    // this.
    AudioClipEditorComponent(TimelineClipLaneArea& lane, const TimelineViewState& timelineView);
    ~AudioClipEditorComponent() override;

    void setTransport(synth::TransportService* transport) noexcept { transport_ = transport; }

    // ---- Open and close ----
    void openClip(synth::ClipId id); // a no-op for a missing or MIDI clip
    void closeEditor();
    bool isOpen() const noexcept { return clipId_.isValid(); }
    // The piece the header, the handles and the keys act on; a cut leaves several in the span.
    synth::ClipId getClipId() const noexcept { return clipId_; }
    const AudioClipSpan& getSpan() const noexcept { return span_; }
    std::vector<synth::ClipId> pieces() const;
    // Called on every document change: repaints (the view stays put), and asks to close when nothing is left to show.
    void refreshFromDoc();
    std::function<void()> onCloseRequested; // Escape, the back chip, or the clip going away; not closeEditor()
    std::function<void()> onAboutToClose;   // just before such a close, so the owner can picture it
    std::function<void()> onHorizontalViewChanged;
    std::function<void(const juce::String&)> onShowMessage;

    // ---- Edit tools, pieces and their menu (AudioClipEditorTools.cpp) ----
    void setActiveTool(EditTool tool); // the timeline's tool, pushed by the panel
    std::function<void()> onSplitAtPlayhead;
    juce::PopupMenu buildPieceMenu(synth::ClipId id, double pointerBeat);
    bool showContextMenuForKeyboardFocus() override;

    // ---- The selected part (AudioClipEditorSelectionEdits.cpp) ----
    enum class SelectionEdit { Delete, KeepOnly, SplitAtEdges, Reverse, Normalize };
    std::optional<AudioClipSpan> selectedPart() const;
    bool canApplySelectionEdit(SelectionEdit edit) const;
    void applySelectionEdit(SelectionEdit edit); // one undo step; nothing without a selection it can act on
    void openNormalizeTo();                      // the level panel for the selected part, or nothing without one
    juce::PopupMenu buildSelectionMenu();
    AudioClipEditorSelection& selection() noexcept { return *selection_; }
    bool isCutFadingForTest() const noexcept;
    /** The cross-fade's old picture: how opaque it is, and test seams standing in for its frames. */
    float cutFadeAlphaForTest() const noexcept;
    void stepCutFadeForTest(double ms);
    void completeCutFadeForTest();
    void lookAndFeelChanged() override;

    // ---- Geometry ----
    int stripFootRoom() const noexcept; // from the editor's foot up to the top of the selection strip
    void setRulerBandHeight(int heightPx);
    int canvasTop() const noexcept { return kToolbarHeight + rulerBandHeight_; }
    int leftGutterWidth() const noexcept { return kGutter; }
    const TimelineViewState& getViewState() const noexcept { return view_; }
    double beatToX(double beat) const noexcept { return kGutter + view_.beatToX(beat); }
    juce::Rectangle<int> clipBodyBounds() const;              // where the current piece is drawn, empty when closed
    juce::Rectangle<int> pieceBounds(synth::ClipId id) const; // empty for a clip that is not a piece
    AudioClipEditorViewport& viewport() noexcept { return *viewport_; }
    void zoomHorizontal(double factor); // Zoom In / Out by key
    void tickEdgeScrollForTest();
    bool isEdgeScrollRunningForTest() const noexcept;

    // ---- LocalPlayheadClient ----
    bool isLocalPlayheadActive() const override { return isOpen(); }
    void setPlayheadBeat(double absoluteBeat) override;

    // ---- Parts ----
    ClipFadeGainHandles& getHandles() noexcept { return *handles_; }
    juce::Button& getBackButton() noexcept { return backButton_; }
    ClipPitchField& getPitchBox() noexcept { return *pitchBox_; }
    juce::Rectangle<int> pitchSlot() const; // the label and the box
    EditorTabWalk& getTabWalk() noexcept { return *tabWalk_; }
    juce::String headerReadout() const; // "Gain -3.0 dB, fade in 2 beats, fade out 0 beats"
    juce::String getAccessibilityValueText() const;
    juce::String getTooltip() override;

    // ---- juce::Component ----
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    /** The beat the Split tool's line stands at, if it shows. */
    std::optional<double> splitPreviewBeat() const noexcept { return splitPreviewBeat_; }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    class StateProbe;
    void attachStateProbe();
    const synth::Clip* clip() const;
    void requestClose();
    void wireViewport();
    void trackEdgeDrag(const juce::MouseEvent& e);
    bool dragScrolls() const;
    void wireSelection();
    void beginSelection(const juce::MouseEvent& e);
    void stepSelection(int direction);
    void revealBeat(double beat);
    void processSelectedPart(SelectionEdit edit); // AudioClipEditorPartEdits.cpp
    bool handlePartProcessKey(const juce::KeyPress& key);
    bool sayPartNeeded(const juce::KeyPress& key);
    // Where a selection's edge goes (AudioClipEditorZeroSnap.cpp): the snapped beat, else a zero crossing.
    bool snapIsOff() const;
    double atZeroCrossing(double beat) const;
    double selectionBeatAtX(int x) const;
    bool handleSelectionKey(const juce::KeyPress& key);
    void edgeScrollTick();
    void stopEdgeScroll();
    void syncPitchBox();
    juce::Rectangle<int> playheadStrip() const;
    void paintHeader(juce::Graphics& g, const synth::Clip* c);
    void paintPiece(juce::Graphics& g, const synth::Clip& c, const synth::Track& track, bool current);
    juce::Rectangle<int> boundsFor(const synth::Clip& c) const;
    void syncCutFade(bool animate);
    // The Split line (AudioClipEditorTools.cpp)
    bool wouldCut(synth::ClipId id, double beat) const;
    juce::Rectangle<int> splitPreviewStrip() const;
    void setSplitPreview(std::optional<double> beat);
    void updateSplitPreview(juce::Point<int> pos);
    void dropStaleSplitPreview();
    void paintSplitPreview(juce::Graphics& g);
    void updateCursor(juce::Point<int> pos);
    synth::ClipId pieceAt(juce::Point<int> pos) const;
    bool takesHandles(synth::ClipId id) const; // a piece whose track is not frozen
    void selectPiece(synth::ClipId id);
    void useToolAt(synth::ClipId id, juce::Point<int> pos);
    void gluePiece(synth::ClipId id);
    void stepPiece(int direction);
    bool handlePieceKey(const juce::KeyPress& key);

    // ---- ClipFadeGainHandles::Host ----
    juce::Component& surface() override { return *this; }
    synth::TimelineDoc* doc() const override;
    AppUndoManager* undoManager() const override;
    double pixelsPerBeat() const override { return view_.pixelsPerBeat; }
    double snappedBeatAtX(int x) const override;
    double beatAtX(double x) const override { return view_.xToBeat(x - kGutter); }
    std::vector<synth::ClipId> clipsWithHandles() const override;
    synth::ClipId clipUnder(juce::Point<int> pos) const override;
    bool isSelected(synth::ClipId id) const override { return id == clipId_; }
    juce::Rectangle<int> clipRect(synth::ClipId id) const override { return pieceBounds(id); }
    synth::ClipId keyTarget() const override { return clipId_; }
    synth::ClipEdgeRamps edgeRamps(const synth::Track& track, const synth::Clip& clip) override;
    bool keyMatches(const juce::KeyPress& key, const char* action, const juce::KeyPress& fallback) const override;
    double keyStepBeats() const override;

    TimelineClipLaneArea& lane_;
    const TimelineViewState& timelineView_;
    synth::TransportService* transport_ = nullptr;
    TimelineViewState view_; // this editor's own beat-to-x mapping, moved only through viewport_
    synth::ClipId clipId_;
    AudioClipSpan span_;
    std::vector<synth::ClipId> known_; // the pieces at the last document change
    double currentStart_ = 0.0;        // where the current piece was, to hand over to a neighbour if it goes
    EditTool tool_ = EditTool::Select;
    int rulerBandHeight_ = 0;
    double playheadBeat_ = 0.0;
    bool hasPlayhead_ = false;
    std::optional<double> splitPreviewBeat_;
    int splitPreviewX_ = 0;
    ClipsBackButton backButton_{"Close the audio editor and go back to the clips (Esc)"};
    std::unique_ptr<ClipFadeGainHandles> handles_;
    std::unique_ptr<EditorTabWalk> tabWalk_;
    std::unique_ptr<ClipPitchField> pitchBox_;
    std::unique_ptr<StateProbe> stateProbe_;
    std::unique_ptr<AudioClipEditorViewport> viewport_;
    // Shared so only the unit that makes it needs its full type.
    std::shared_ptr<EdgeScrollTimer> edgeScroll_;
    std::unique_ptr<AudioClipEditorCutFade> cutFade_;
    std::unique_ptr<AudioClipEditorSelection> selection_;
};

} // namespace synth::ui
