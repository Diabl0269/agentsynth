#pragma once

#include "UI/Layout/NoteLengthMenu/NoteLengthBox.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

// The second line of an LFO's modulator row: the Sync button, then the rate in one fixed slot -- the note menu while
// synced, the Hz bar and its value while not. Flipping Sync cross-fades the two inside the slot and moves nothing. The
// row's height fades the whole line; once too faint to use, its controls take no clicks and no focus. It holds no
// parameter state and wires no edits: ModulatorRow does both. Message thread only.
class ModulatorRateLine : public juce::Component {
public:
    static constexpr int kHeight = 19;
    static constexpr int kSyncWidth = 18;
    static constexpr int kSlotWidth = 186;
    static constexpr int kNoteWidth = 110;
    static constexpr int kReadoutWidth = 42; // "20.0 Hz"

    ModulatorRateLine();
    ~ModulatorRateLine() override;

    juce::ToggleButton& getSync() noexcept { return sync_; }
    NoteLengthBox& getNoteBox() noexcept { return note_; }
    juce::Slider& getRateSlider() noexcept { return *hz_; }

    /** Shows the note menu (true) or the Hz bar, cross-fading when it is a change on screen; `land` never fades. */
    void setSynced(bool synced, bool land = false);
    bool isSynced() const noexcept { return synced_; }
    bool isFading() const noexcept { return fade_.isRunning(); }
    /** 0 = the Hz bar, 1 = the note menu, between while they cross-fade. */
    float getNoteShare() const noexcept { return noteShare_; }
    /** Steps the cross-fade by hand, `ms` after its first frame. */
    void stepFadeForTest(double ms) { fade_.stepForTest(ms); }

    /** How visible the line is in a row `rowHeight` px tall: 1 from the default height up, 0 at the smallest. */
    static float opacityAt(int rowHeight);
    void setLineOpacity(float opacity);
    float getLineOpacity() const noexcept { return lineOpacity_; }
    /** False once the line is too faint to use: its controls then take no clicks and no focus. */
    bool isLive() const noexcept { return lineOpacity_ >= 0.5f; }
    /** Called just before controls holding keyboard focus stop taking it because the line faded; may be null. */
    std::function<void()> onFocusLeaving;
    /** True when a click at `point` (this component's coordinates) belongs to one of its controls. */
    bool hasControlAt(juce::Point<int> point) const;

    void resized() override;
    void paintOverChildren(juce::Graphics& g) override;

private:
    void applyLook();

    juce::ToggleButton sync_;
    NoteLengthBox note_;
    std::unique_ptr<juce::Slider> hz_; // a FineDragSlider, made in the .cpp
    juce::Rectangle<int> readout_;
    bool synced_ = false;
    float noteShare_ = 0.0f;
    float lineOpacity_ = 1.0f;
    juce::VBlankAnimatorUpdater updater_{this};
    AnimationDriver fade_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModulatorRateLine)
};

} // namespace synth::ui
