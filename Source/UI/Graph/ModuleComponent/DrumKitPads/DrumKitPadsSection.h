#pragma once

// The Drum Kit card's pads area, under the master Level: the "Pads" count stepper (4 to 32 in fours), the pad grid,
// a caption line, and the picked pad's controls. docs/modules/drum-kit.md#the-card.

#include "Modules/DrumKit/DrumKitModule.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadControls.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadGrid.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadKeyRow.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadSoundMenu.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/PadTargetCable.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/PadTargetMark.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/PadsCaption.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/InstrumentChrome.h"
#include "UI/Layout/FadeVisibility.h"
#include <memory>

namespace synth::ui {

class DrumKitPadsSection {
public:
    static constexpr int kGridGap = 6;
    static constexpr int kCaptionGap = DrumPadGrid::kRingRoom; // the grid's ring room ends where the caption starts
    static constexpr int kCaptionHeight = 20;                  // the Show all chip's pill height
    static constexpr int kControlsGap = 8;
    static constexpr int kSectionGap = 8;
    static constexpr int kHintMs = 1800;

    /** The height the area takes for `kit`'s pad count; what layout() returns minus its `y`. */
    static int height(const DrumKitModule& kit);
    /** How many pads beyond the count hold a sound or a setting of their own. */
    static int hiddenPadsWithSettings(const DrumKitModule& kit);

    /** Adds its components to `host.card`; the kit must outlive this. */
    DrumKitPadsSection(const InstrumentChrome::Host& host, DrumKitModule& kit);
    ~DrumKitPadsSection();

    /** Places the area from `y` at `x`, `w` wide, and returns the y below it. */
    int layout(int y, int x, int w, bool apply);
    /** Follows the kit (undo, a project load, the audio thread's last pad) and ends the pick hint. */
    void poll();

    /** Sets the pad count as one undo step and resizes the card. */
    void setPadCountUndoably(int count);
    /** Flips pad `index`'s Shown switch as one undo step. Hiding a drum that has hits in a clip asks first (the
     *  Host's confirmHidePad); a hidden pad still plays. */
    void setPadShown(int index, bool shown);
    /** Show all as a toggle, one undo step: shows every pad, or hides again the ones its last press brought back. */
    void toggleShowAll();
    /** "2 hidden" while any pad within the count is off, "2 shown again" while Show all can hide them again, else
     *  empty. */
    juce::String hiddenCaption() const;

    // ---- Following the song key (DrumKitPadsSectionKey.cpp); each edit is one undo step ----
    void setPadFollowsKeyUndoably(int index, bool follows);
    void setPadRootUndoably(int index, int note);
    /** "Pluck 2 and Pluck 3 both sound E3" when the key lands two instrument pads together, else empty. */
    juce::String sharedNoteText() const;
    DrumPadKeyRow& keyRow() noexcept { return keyRow_; }

    // ---- A pad's sound (DrumKitPadsSectionSound.cpp); each edit is one undo step ----
    /** Opens pad `index`'s Sound menu (from the Sound row) or its pad menu (right-click, Shift+F10). */
    void openMenu(int index, bool padMenu, bool keyboard);
    /** Does what item `result` of the last menu built for `index` says. */
    void applyMenuResult(int index, int result);
    void applyChoice(int index, const DrumPadSoundMenu::Choice& choice);
    /** Pad `index` plays `file`; false (no undo step) when it cannot be read. */
    bool setPadFileUndoably(int index, const juce::File& file);
    void setInstrumentPitchUndoably(int index, int pitch);
    /** Pad `index` answers `note` (0..127) as one undo step; its sound and knobs stay. */
    void setPadNoteUndoably(int index, int note);
    /** The key every pad's Tune lands on, as one undo step: the song key, or `key` (none: any semitone). */
    void setTuneScaleUndoably(bool followSong, const std::optional<synth::MusicalScale>& key);
    /** Opens pad `index`'s colour picker beside `anchor`; closing it records one undo step. */
    void openColourPicker(int index, juce::Component& anchor);
    /** Back to pad `index`'s default colour, as one undo step. */
    void useDefaultColour(int index);
    /** Shows the module instrument pad `index` plays on the canvas. */
    void showInstrument(int index);
    /** Lights the card of the instrument the pointed-at pad plays (or the pad picked by key), on the
     *  canvas; clears it for any other pad. */
    void refreshTargetMark();
    const PadTargetMarks& targetMarks() const noexcept { return targetMarks_; }
    PadTargetCables& targetCables() noexcept { return targetCables_; }
    /** What pad `index` plays, as {name, detail}: "Pluck 1", "instrument"; a removed module says so. */
    std::pair<juce::String, juce::String> describeSound(int index) const;
    /** Set by tests: takes the colour picker instead of opening it. */
    std::function<void(std::unique_ptr<juce::Component> picker)> showPickerForTest;
    DrumPadSoundMenu& soundMenu() noexcept { return soundMenu_; }
    /** Set by tests: called with the menu instead of showing it. */
    std::function<void(juce::PopupMenu& menu, int index, bool padMenu)> showMenuForTest;

    CardStepper& stepper() noexcept { return stepper_; }
    DrumPadGrid& grid() noexcept { return grid_; }
    DrumPadControls& controls() noexcept { return controls_; }
    const DrumPadControls& controls() const noexcept { return controls_; }
    PadsCaption& caption() noexcept { return caption_; }
    /** The "Show all" chip on the Pads row, visible while any pad is hidden or Show all can hide them again (then lit).
     */
    juce::ToggleButton& showAllChip() noexcept { return showAll_; }
    /** The last thing said to a screen reader ("Snare picked"). */
    const juce::String& lastAnnouncement() const noexcept { return lastAnnouncement_; }

private:
    class CountStepper : public CardStepper {
    public:
        using CardStepper::CardStepper;
        bool keyPressed(const juce::KeyPress& key) override;
    };

    void picked(int index, bool played);
    void refreshFromKit();
    void refreshStepper();
    void refreshCaption();
    bool editPadUndoably(const std::function<bool()>& change);
    void relinkInstruments();
    void wireSoundControls();
    void wireFollowControls();
    void refreshFollow();
    juce::AudioProcessorGraph::Node* nodeForUuid(const juce::String& uuid) const;
    void chooseFileFor(int index);
    juce::String dropHint() const;
    void placeCaption();
    void placePadsRow();
    void relayoutIfGridResized();

    InstrumentChrome::Host host_;
    DrumKitModule& kit_;
    juce::Label stepperLabel_{"Pads label", "Pads"};
    CountStepper stepper_{"Pads"};
    DrumPadKeyRow keyRow_;
    DrumPadGrid grid_;
    PadsCaption caption_{"Pads caption", juce::String()};
    juce::ToggleButton showAll_{"Show all"};
    FadeVisibility showAllFade_{&showAll_};
    juce::Rectangle<int> padsRow_;
    juce::Rectangle<int> captionRow_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); // a confirmation can outlive the card
    DrumPadControls controls_;
    synth::drums::PadTable shownTable_;
    bool shownRecordedKit_ = false;
    int shownGeneration_ = -1;
    juce::String hint_;
    juce::String shownShared_;
    juce::uint32 hintUntil_ = 0;
    juce::String lastAnnouncement_;
    DrumPadSoundMenu soundMenu_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::uint32_t shownLinks_ = 0;
    bool shownOutline_ = false;
    PadTargetMarks targetMarks_;
    PadTargetCables targetCables_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumKitPadsSection)
};

} // namespace synth::ui
