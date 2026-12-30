#pragma once

// PreviewSoundRow: the "Preview sound" switch the piano roll's small panels (Groove, Quantise amount) share, with the
// line under it that says why nothing would be heard. The setting is one for both, saved, on at first.
// docs/timeline/piano-roll.md#hearing-a-change-before-it-is-made. Message thread only.

#include "UI/Layout/FadeAmount.h"
#include <functional>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

inline constexpr const char* kPreviewSoundSettingsKey = "previewSoundInPanels";

/** The setting: on when nothing is saved (or `settings` is null). */
bool previewSoundEnabledIn(juce::PropertiesFile* settings);
void setPreviewSoundEnabledIn(juce::PropertiesFile* settings, bool enabled);

class PreviewSoundRow final : public juce::Component {
public:
    static constexpr int kRowHeight = 24;
    static constexpr int kReasonHeight = 24;

    /** `silentReason` is empty when the sound can be heard. `idPrefix` starts the switch's component id. */
    PreviewSoundRow(const juce::String& idPrefix, bool on, const juce::String& silentReason);

    int preferredHeight() const { return kRowHeight + (reason_.isEmpty() ? 0 : kReasonHeight); }
    bool isOn() const { return switch_.getToggleState(); }
    juce::ToggleButton& switchButton() noexcept { return switch_; }
    juce::String reasonText() const { return reason_; }

    /** The user flipped the switch. */
    std::function<void(bool on)> onChange;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    juce::ToggleButton switch_;
    juce::String reason_;
    FadeAmount waves_{*this}; // the speaker with waves (on) against the crossed one (off)
};

} // namespace synth::ui
