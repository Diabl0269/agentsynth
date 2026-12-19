#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/ClipEditorHeader.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"
#include "UI/Timeline/TimelinePlayheadOverlay.h"
#include "UI/Timeline/TimelineViewState.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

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

class AudioClipEditorComponent
    : public juce::Component
    , public juce::SettableTooltipClient
    , public TimelinePlayheadOverlay::LocalPlayheadClient
    , private ClipFadeGainHandles::Host {
public:
    static constexpr int kToolbarHeight = 20; // the piano roll's, so the ruler sits at the same height
    static constexpr int kGutter = 16;        // left of the clip start, so the fade in handle is clear of the edge
    static constexpr int kRightPad = 16;
    static constexpr int kBodyPad = 8; // above and below the waveform
    static constexpr int kHandleSize = 14;

    // `lane` supplies the document, undo, keys and waveform painter; `timelineView` the snap setting. Both outlive
    // this.
    AudioClipEditorComponent(TimelineClipLaneArea& lane, const TimelineViewState& timelineView);
    ~AudioClipEditorComponent() override;

    void setTransport(synth::TransportService* transport) noexcept { transport_ = transport; }

    // ---- Open and close ----
    void openClip(synth::ClipId id); // a no-op for a missing or MIDI clip
    void closeEditor();
    bool isOpen() const noexcept { return clipId_.isValid(); }
    synth::ClipId getClipId() const noexcept { return clipId_; }
    // Called on every document change: repaints, and asks to close when the clip is gone or no longer audio.
    void refreshFromDoc();
    std::function<void()> onCloseRequested; // Escape, the back chip, or the clip going away; not closeEditor()
    std::function<void()> onAboutToClose;   // just before such a close, so the owner can picture it
    std::function<void()> onHorizontalViewChanged;

    // ---- Geometry ----
    void setRulerBandHeight(int heightPx);
    int canvasTop() const noexcept { return kToolbarHeight + rulerBandHeight_; }
    int leftGutterWidth() const noexcept { return kGutter; }
    const TimelineViewState& getViewState() const noexcept { return view_; }
    double beatToX(double beat) const noexcept { return kGutter + view_.beatToX(beat); }
    juce::Rectangle<int> clipBodyBounds() const; // where the clip is drawn, empty when closed

    // ---- LocalPlayheadClient ----
    bool isLocalPlayheadActive() const override { return isOpen(); }
    void setPlayheadBeat(double absoluteBeat) override;

    // ---- Parts ----
    ClipFadeGainHandles& getHandles() noexcept { return *handles_; }
    juce::Button& getBackButton() noexcept { return backButton_; }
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
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    class StateProbe;
    void attachStateProbe();
    const synth::Clip* clip() const;
    void requestClose();
    void fitViewToClip();
    juce::Rectangle<int> playheadStrip() const;
    void paintHeader(juce::Graphics& g, const synth::Clip* c);
    void paintBody(juce::Graphics& g, const synth::Clip& c, const synth::Track& track);

    // ---- ClipFadeGainHandles::Host ----
    juce::Component& surface() override { return *this; }
    synth::TimelineDoc* doc() const override;
    AppUndoManager* undoManager() const override;
    double pixelsPerBeat() const override { return view_.pixelsPerBeat; }
    double snappedBeatAtX(int x) const override;
    double beatAtX(double x) const override { return view_.xToBeat(x - kGutter); }
    std::vector<synth::ClipId> clipsWithHandles() const override;
    juce::Rectangle<int> clipRect(synth::ClipId id) const override;
    synth::ClipId keyTarget() const override { return clipId_; }
    bool keyMatches(const juce::KeyPress& key, const char* action, const juce::KeyPress& fallback) const override;
    double keyStepBeats() const override;

    TimelineClipLaneArea& lane_;
    const TimelineViewState& timelineView_;
    synth::TransportService* transport_ = nullptr;
    TimelineViewState view_; // this editor's own beat-to-x mapping: the whole clip fits the width
    synth::ClipId clipId_;
    int rulerBandHeight_ = 0;
    double playheadBeat_ = 0.0;
    bool hasPlayhead_ = false;
    ClipsBackButton backButton_{"Close the audio editor and go back to the clips (Esc)"};
    std::unique_ptr<ClipFadeGainHandles> handles_;
    std::unique_ptr<EditorTabWalk> tabWalk_;
    std::unique_ptr<StateProbe> stateProbe_;
};

} // namespace synth::ui
