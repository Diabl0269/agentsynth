#pragma once

#include "Music/MusicalScale.h"
#include "UI/Controls/RangeSlider/RangeSlider.h"
#include "UI/Library/SoundBrowser/SoundFilterChipGroup.h"
#include "UI/Library/SoundBrowser/SoundFilterModel.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <utility>
#include <vector>

namespace synth::ui {

class KeyField;
class KeyAuditioner; // UI/Layout/KeyPicker/KeyAuditioner.h
class PopoverSlot;   // UI/Layout/PopupHost.h

/** The Filters panel of the Sounds view: Kind, Sound, Tempo, Key, Length and Place, each a control that edits one
 *  `SoundFilterModel`. Up and Down step from control to control (see the Sounds view); Esc asks to close the panel. */
class SoundFilterPanel : public juce::Component {
public:
    static constexpr int kPad = 10;
    /** The least the open panel shows before it may shrink further: two rows of its controls. */
    static constexpr int kMinVisibleHeight = 64;

    explicit SoundFilterPanel(SoundFilterModel& model);
    ~SoundFilterPanel() override;

    /** The user changed a filter. */
    std::function<void()> onChanged;
    /** Esc was pressed inside the panel. */
    std::function<void()> onCloseRequested;

    /** Brings every control in line with the model (after a chip was removed, or the song key changed). */
    void syncFromModel();
    /** The places the Place menu lists: id and name. */
    void setPlaces(std::vector<std::pair<juce::String, juce::String>> places);
    /** The height the panel needs when `width` wide. */
    int heightForWidth(int width) const;

    SoundFilterChipGroup& kindGroup() { return kind_; }
    SoundFilterChipGroup& soundGroup() { return sound_; }
    SoundFilterChipGroup& nearTempoGroup() { return nearTempo_; }
    SoundFilterChipGroup& songKeyGroup() { return songKey_; }
    RangeSlider& tempoSlider() { return tempo_; }
    KeyField& keyField() { return *keyField_; }
    /** Plays the scale of a key hovered in the Key filter's picker; the app wires its default sound. */
    KeyAuditioner& getKeyAuditioner() { return *auditioner_; }
    /** Opens the key picker, major and minor only, under the Key field. */
    void openKeyPicker();
    /** Fades the key picker out; nothing when none is open. */
    void closeKeyPicker();
    /** Launches the picker; unset = a popover from the field. Tests replace it to keep the picker in hand. */
    std::function<void(std::unique_ptr<juce::Component> picker, juce::Rectangle<int> screenArea)> keyPickerLauncher;
    juce::ComboBox& lengthBox() { return lengthBox_; }
    juce::ComboBox& placeBox() { return placeBox_; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    void changed();
    void tempoChanged(double lower, double upper);
    void updateTempoReadout();
    void keyChosen(const std::optional<MusicalScale>& key);
    void lengthChosen();
    void placeChosen();
    void layoutRows(int width, bool apply);

    SoundFilterModel& model_;
    SoundFilterChipGroup kind_{"Kind", "one-shots, loops or instruments"};
    SoundFilterChipGroup sound_{"Sound", "drums, bass, keys, vocals, FX or strings"};
    RangeSlider tempo_;
    SoundFilterChipGroup nearTempo_{"Near song tempo", "sounds near the song's tempo"};
    SoundFilterChipGroup songKey_{"Song key", "sounds in the song's key"};
    std::unique_ptr<KeyField> keyField_;
    std::unique_ptr<KeyAuditioner> auditioner_;
    std::unique_ptr<PopoverSlot> keyPopover_;
    juce::ComboBox lengthBox_, placeBox_;
    std::vector<std::pair<juce::String, juce::String>> places_;
    bool syncing_ = false;
    int layoutHeight_ = 0;

    struct Label {
        juce::String text;
        juce::Rectangle<int> area;
    };
    std::vector<Label> labels_;
    juce::Rectangle<int> tempoReadout_;
    juce::String tempoReadoutText_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundFilterPanel)
};

} // namespace synth::ui
