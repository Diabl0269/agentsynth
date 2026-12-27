#pragma once

// The Sampler's Start and End: two handles on the waveform, each a juce::Slider so the card gives it the same cable
// landing, mod dot, MIDI Learn, automation menu and accessible name as a knob. Start's flag is at the top pointing
// right, End's at the bottom pointing left.

#include "Modules/SamplerModule.h"
#include "UI/Controls/FineDrag/FineDrag.h"
#include "UI/Controls/FineDrag/FineDragSlider.h"
#include "UI/Graph/CardWidgets/CardControlGestures.h"
#include "UI/Layout/FadeVisibility.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

namespace synth::ui {

class NonModalLabel;

class SampleRegionHandle
    : public FineDragSlider
    , public CardControlGestures {
public:
    enum class Edge { Start, End };

    static constexpr int kFlagWidth = 9;
    static constexpr int kFlagHeight = 9;
    static constexpr int kLineReach = 5; ///< How far either side of its line a handle can be grabbed, px.

    /** The sampler and the parameter must outlive this, or releaseBinding() is called first. */
    SampleRegionHandle(Edge edge, SamplerModule& sampler, juce::RangedAudioParameter& param);
    ~SampleRegionHandle() override;

    /** The other handle: neither crosses it by drag, key or typing. Set on both before use. */
    void setPartner(SampleRegionHandle* partner) noexcept { partner_ = partner; }
    /** The control Tab reaches just before these handles. */
    void setTabAfter(juce::Component* control) noexcept { tabAfter_ = control; }
    juce::Component* getTabAfter() const noexcept { return tabAfter_; }
    /** False while the wave has no handle (no sample yet, Instrument mode): a cable then parks elsewhere. The intent,
     *  not the visibility, so it is right from the first frame of the fade. */
    void setOnWave(bool onWave) noexcept { onWave_ = onWave; }
    bool isOnWave() const noexcept { return onWave_; }
    /** The waveform's rectangle in the parent's coordinates; the handle places itself over it. */
    void setTrack(juce::Rectangle<int> track);
    /** Re-places the handle from the value shown now. Call after a value set without notification. */
    void syncPosition();
    /** Called after the handle moved (cables and mod dots follow it). */
    std::function<void()> onMoved;
    /** The module is already freed: let go of the parameter without touching it. */
    void releaseBinding() { attachment_.release(); }

    Edge getEdge() const noexcept { return edge_; }
    juce::Label& getCaption() noexcept { return caption_; }
    juce::Rectangle<int> getTrack() const noexcept { return track_; }
    /** The line's x in the parent's coordinates for a proportion of the sample. */
    float xFor(double proportion) const noexcept;
    float lineX() const; ///< Where the line is drawn now, parent coordinates.
    /** Where a cable and the mod dot land, in the handle's own coordinates. */
    juce::Point<float> landingPoint() const;

    /** Which handle a press at `point` (track coordinates) takes: a flag first, else the nearer line, and only the
     *  flags while the lines sit on top of each other. */
    static std::optional<Edge> pickHandle(juce::Point<float> point, float startX, float endX, float trackHeight);
    /** The zero crossing nearest `proportion` within 20 ms of the sample, or `proportion` when there is none. */
    static double settleOnZeroCrossing(const synth::sampler::SampleData& sample, double proportion);

    /** The dashed line at where modulation moves a handle, in the parent's coordinates. */
    static void paintModulatedLine(juce::Graphics& g, juce::Rectangle<int> track, float x, juce::Colour colour);
    bool hitTest(int x, int y) override;
    void paint(juce::Graphics& g) override;
    void valueChanged() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;

    /** The open "type a value" editor, or null. */
    juce::Label* getValueEditor() const noexcept;

private:
    double clampToPartner(double value) const;
    void setAsOneGesture(double value);
    void openValueEditor();
    /** `hadKeys`: the editor held the keys as it closed, so they come back to the handle. */
    void closeValueEditor(bool hadKeys = false);
    void cancelDrag();

    const Edge edge_;
    SamplerModule& sampler_;
    juce::RangedAudioParameter& param_;
    SampleRegionHandle* partner_ = nullptr;
    juce::Component::SafePointer<juce::Component> tabAfter_;
    juce::Rectangle<int> track_;
    bool onWave_ = false;
    juce::Label caption_;
    std::optional<juce::Slider::ScopedDragNotification> drag_; ///< Engaged for a whole drag.
    double dragStartValue_ = 0.0;
    float grabOffset_ = 0.0f; ///< Pointer x minus the line's x at the press, so a press never jumps the value.
    FineDrag fine_;           ///< Shift slows a drag; fed parent coordinates, as the handle moves under the pointer.
    std::unique_ptr<NonModalLabel> editor_;
    std::unique_ptr<juce::SliderParameterAttachment> attachment_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleRegionHandle)
};

// "No sound: Start is past End", over the wave while modulation puts Start past End. A fast LFO crosses the handles
// several times a second, so it fades in, stays for kHoldMs after the last crossing and then fades out; under Reduce
// Motion it appears and goes without the fade. The timer runs only for that hold.
class PastEndNotice
    : public juce::Component
    , public juce::Timer {
public:
    static constexpr int kHoldMs = 600;

    PastEndNotice();
    /** Called each ring frame with whether the handles are crossed now. */
    void setCrossed(bool crossed);
    /** Goes now, without the hold: the handles themselves have left the wave. */
    void dismiss();
    /** Places it in the middle of the waveform, `track` in the parent's coordinates. */
    void setTrack(juce::Rectangle<int> track);
    void timerCallback() override;
    void paint(juce::Graphics& g) override;

private:
    void show(bool shown);

    FadeVisibility fade_{this};
};

} // namespace synth::ui
