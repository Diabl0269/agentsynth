#pragma once

// The Drum Kit card's chrome above the body: the clip knobs (DrumKitClipKnobs), the instrument picker (drum kits, SFZ
// files, the user's recordings, or "Synth drums" to go back to the synth voices), a caption line, and the "Drum
// machine" button that opens the step grid on the track playing this kit (disabled, with the reason as its tooltip,
// while none does). Under the body's picker and button it places the pads area (DrumKitPadsSection), above the body's
// Out lane (the master Level).

#include "Modules/DrumKit/DrumKitModule.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumKitPadsSection.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitClipKnobs.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/InstrumentChrome.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/InstrumentPickerRow.h"

namespace synth::ui {

class MissingSoundNotice;
class DrumKitChrome : public InstrumentChrome {
public:
    /** The height the chrome adds above the body, not counting a missing-sound notice (MissingSoundNotice::heightFor).
     */
    static int height();

    /** The kit must outlive this. */
    DrumKitChrome(Host host, DrumKitModule& kit);
    ~DrumKitChrome() override;

    int layout(int y, int contentX, int contentW, int narrowX, int narrowW, bool apply) override;
    int layoutAfterChrome(int y, int contentX, int contentW, bool apply) override {
        return pads_.layout(y, contentX, contentW, apply);
    }
    void poll() override;
    void refreshLoaded() override { row_.refresh(); }
    void releaseBindings() override {
        clipKnobs_.releaseBindings();
        pads_.controls().releaseBindings();
        pads_.keyRow().releaseBindings();
    }
    float padRingAlpha() const override { return pads_.controls().arrivingRingAlpha(); }
    std::optional<LeavingRing> leavingPadRing(const juce::String& paramId) const override {
        if (const auto ring = pads_.controls().leavingRing(paramId))
            return LeavingRing{ring->knob, ring->alpha};
        return std::nullopt;
    }

    DrumKitClipKnobs& getClipKnobs() noexcept { return clipKnobs_; }
    InstrumentPickerRow& getRow() noexcept { return row_; }
    juce::Button& getDrumMachineButton() noexcept { return drumMachineButton_; }
    juce::Button* editorButton() override { return &drumMachineButton_; }
    DrumKitPadsSection& getPads() noexcept { return pads_; }
    /** Null until the kit has had a sound missing. */
    MissingSoundNotice* getMissingNotice() noexcept { return notice_.get(); }
    /** Re-reads what a press will open and words the button's tooltip to match. */
    void refreshDrumMachineButton();

private:
    juce::String captionText() const;
    const Host& addDrumMachineButton(const Host& host);

    DrumKitModule& kit_;
    InstrumentChrome::Host host_;
    DrumKitClipKnobs clipKnobs_; // before the picker, so Tab meets it first
    InstrumentPickerRow row_;
    std::unique_ptr<juce::TextButton> drumMachineButtonOwned_; // a CardEditorKeyButton, made in the .cpp
    juce::TextButton& drumMachineButton_;
    DrumKitPadsSection pads_;
    std::unique_ptr<MissingSoundNotice> notice_;
    int pollsSinceRefresh_ = 0;
    int captionCount_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumKitChrome)
};

} // namespace synth::ui
