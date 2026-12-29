// PickerColourSurfacesShapes.cpp -- picker users for a shape's colour (the Filter card's morph map and the shape
// window's, each showing on both maps, the chip and the key strip) and for the piano roll's note colours in Settings.
// The drum pads are in UndoGlideSurfacesColour.cpp.
#include "../ModuleViews/ShapeEditor/ShapeEditorTestHelpers.h"
#include "../PianoRoll/PianoRollTestHelpers.h"
#include "PickerColourSurfaces.h"
#include "UI/Chrome/ColourPickerPopup.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/PerNoteBar.h"
#include "UI/ModuleViews/ShapeEditor/ShapeListEditor.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include "UI/PianoRoll/NoteOverrideGlide.h"
#include "UI/Settings/AppearanceSettingsTab.h"
#include "UI/Theme/ThemeManager.h"

namespace picker_colour_test {

namespace {

using synth::ui::MorphMap;

/** Shape 0's colour, picked on the card's map or on the shape window's, with both open. */
class ShapeColour : public PickerUser {
public:
    explicit ShapeColour(bool inWindow)
        : inWindow_(inWindow) {
        map_.setSize(252, 150);
        controller_ = std::make_unique<synth::ui::ShapeMapController>(map_, *rig_.adapter);
        editor_ = std::make_unique<synth::ui::ShapeListEditor>(rig_.adapter, 0);
        strip().setSize(400, 60);
        strip().cycle(strip().getBaseNote()); // a key on shape 0, so its dot is painted
        refresh();
        for (const auto& place : shown())
            place.step(1000.0);
    }
    std::unique_ptr<juce::Component> openPicker() override {
        return (inWindow_ ? editor_->getMap() : map_).buildDotColourPicker(0);
    }
    void refresh() override { // the card's poll and the shape window's
        controller_->refresh();
        editor_->refresh();
    }
    std::vector<Shown> shown() override {
        return {{"card map dot", [this] { return map_.getDrawnDotColour(0); },
                 [this](double ms) { map_.stepMoveGlideForTest(ms); }},
                {"window map dot", [this] { return editor_->getMap().getDrawnDotColour(0); },
                 [this](double ms) { editor_->getMap().stepMoveGlideForTest(ms); }},
                {"window chip", [this] { return editor_->getDrawnChipColour(0); },
                 [this](double ms) { editor_->stepChipColourGlideForTest(ms); }},
                {"key strip dot", [this] { return strip().getDrawnShapeColour(0); },
                 [this](double ms) { strip().colourGlide().stepForTest(ms); }}};
    }

private:
    synth::ui::NoteKeyStrip& strip() { return editor_->getPerNoteBar()->getKeyStrip(); }

    OffScreenEases offScreen_;
    bool inWindow_;
    synth::ui::test::ShapeRig rig_;
    MorphMap map_;
    std::unique_ptr<synth::ui::ShapeMapController> controller_;
    std::unique_ptr<synth::ui::ShapeListEditor> editor_;
};

/** A settings file of its own, removed at the end. */
struct TemporarySettings {
    juce::ApplicationProperties props;
    TemporarySettings() {
        juce::PropertiesFile::Options opts;
        opts.applicationName = "Agent Synth Picker Test " + juce::Uuid().toDashedString();
        opts.folderName = "Agent Synth Picker Test";
        opts.filenameSuffix = "settings";
        opts.osxLibrarySubFolder = "Application Support";
        opts.storageFormat = juce::PropertiesFile::storeAsXML;
        props.setStorageParameters(opts);
    }
    ~TemporarySettings() {
        if (auto* s = props.getUserSettings())
            s->getFile().deleteFile();
    }
};

/** A pitch class's note colour in Settings, with the piano roll open: the swatch and the notes. */
class NoteColours : public PickerUser {
public:
    NoteColours() {
        const auto track = roll_.doc.addTrack(synth::TrackKind::Midi, "Track 1");
        const auto clip = roll_.doc.addClip(track, 0.0, 8.0, "Clip");
        note_ = roll_.doc.addNote(clip, makeNote(1.0, 60 + kPitchClass));
        roll_.open(clip);
        refresh();
    }
    std::unique_ptr<juce::Component> openPicker() override { return tab_.buildNoteColourPicker(kPitchClass); }
    void refresh() override { // the settings file's change message, as the timeline panel answers it
        roll_.roll.setNoteColourOverrides(synth::ui::loadNoteColourOverrides(*settings_.props.getUserSettings()));
    }
    std::vector<Shown> shown() override {
        return {{"settings swatch", [this] { return tab_.getNoteSwatchPreviewColour(kPitchClass); },
                 [this](double ms) { tab_.noteColourGlideForTest().stepForTest(ms); }},
                {"note", [this] { return roll_.roll.notePaintFor(*roll_.doc.getNote(note_)).fill; },
                 [this](double ms) { roll_.roll.noteColourGlideForTest().stepForTest(ms); }}};
    }

private:
    static constexpr int kPitchClass = 3;
    OffScreenEases offScreen_;
    TemporarySettings settings_;
    synth::theme::ThemeManager themes_;
    AppearanceSettingsTab tab_{themes_, settings_.props};
    PianoRollFixture roll_;
    synth::NoteId note_;
};

} // namespace

void appendShapeUsers(std::vector<Entry>& list) {
    list.push_back({"Morph map dot", [] { return std::make_unique<ShapeColour>(false); }});
    list.push_back({"Shape window dot", [] { return std::make_unique<ShapeColour>(true); }});
    list.push_back({"Note colour in Settings", [] { return std::make_unique<NoteColours>(); }});
}

} // namespace picker_colour_test
