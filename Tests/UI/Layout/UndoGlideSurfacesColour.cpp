// UndoGlideSurfacesColour.cpp -- the registry fixtures for a colour changed through its real commit path: the morph
// map's dot colour (the card's map and the shape window's) and the shape window's chips. drawn() is the red channel
// (0..255) of the colour as drawn; the two colours differ in red by construction (docs/layout/undo-glide.md).
#include "../Graph/CardBody/CardCanvas.h"
#include "../ModuleViews/ShapeEditor/ShapeEditorTestHelpers.h"
#include "../PianoRoll/PianoRollTestHelpers.h"
#include "../Timeline/AutomationLanes/AutomationLanesModulatorHost.h"
#include "../Timeline/TimelineSectionStrip/TimelineSectionStripFixture.h"
#include "AppUndoManager.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "PickerColourSurfaces.h"
#include "Transport/TransportService.h"
#include "UI/Chrome/ColourPickerPopup.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadColour.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/PerNoteBar.h"
#include "UI/ModuleViews/ShapeEditor/ShapeListEditor.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include "UI/PianoRoll/NoteOverrideGlide.h"
#include "UI/Settings/AppearanceSettingsTab.h"
#include "UI/Theme/ThemeManager.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/AutomationLaneHeaderComponent.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRow.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineRoutingPane/TimelineRoutingPane.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include "UI/Timeline/TrackColour.h"
#include "UI/Timeline/TrackColourPicker.h"
#include "UndoGlideSurfaces.h"

namespace undo_glide_test {

namespace {

using synth::ui::MorphMap;
using synth::ui::ShapeListEditor;
using synth::ui::ShapeMapController;

enum class Where { cardMap, windowMap, windowChip };

/** Shape 0's colour, changed the way the colour picker's close does (one undo step). */
class DotColourSurface : public Surface {
public:
    explicit DotColourSurface(Where where)
        : where_(where) {
        MorphMap::setAnimateOffScreenForTest(true);
        if (where_ == Where::cardMap) {
            map_ = std::make_unique<MorphMap>();
            map_->setSize(252, 150);
            controller_ = std::make_unique<ShapeMapController>(*map_, *rig_.adapter);
            controller_->refresh();
        } else {
            editor_ = std::make_unique<ShapeListEditor>(rig_.adapter, 0);
        }
    }
    ~DotColourSurface() override { MorphMap::setAnimateOffScreenForTest(false); }

    void move() override {
        const auto was = drawnColour();
        // A colour whose red is far from the old one.
        const auto to = juce::Colour::fromRGB(was.getRed() < 128 ? 255 : 0, 90, 200);
        mapOwner().onCommitDotColour(0, std::nullopt, std::optional<juce::uint32>(to.getARGB()));
        refreshFromModel();
    }
    bool undo() override { return restore(false); }
    bool redo() override { return restore(true); }
    double drawn() const override { return drawnColour().getRed(); }
    bool gliding() const override {
        return where_ == Where::windowChip ? editor_->isChipColourGliding(0) : mapOwner().isMoveGliding();
    }
    void stepTo(double elapsedMs) override {
        if (where_ == Where::windowChip)
            editor_->stepChipColourGlideForTest(elapsedMs);
        else
            mapOwner().stepMoveGlideForTest(elapsedMs);
    }
    juce::Component* paintedComponent() override {
        return where_ == Where::windowChip ? editor_->getChip(0) : &mapOwner();
    }

private:
    MorphMap& mapOwner() const { return where_ == Where::cardMap ? *map_ : editor_->getMap(); }
    juce::Colour drawnColour() const {
        return where_ == Where::windowChip ? editor_->getDrawnChipColour(0) : mapOwner().getDrawnDotColour(0);
    }
    void refreshFromModel() {
        if (where_ == Where::cardMap)
            controller_->refresh();
        else
            editor_->refresh();
    }
    bool restore(bool forward) {
        const bool did = forward ? rig_.undo.redo() : rig_.undo.undo();
        refreshFromModel(); // what the card's poll and the shape window's poll run after a restore
        return did;
    }

    Where where_;
    synth::ui::test::ShapeRig rig_;
    std::unique_ptr<MorphMap> map_;
    std::unique_ptr<ShapeMapController> controller_;
    std::unique_ptr<ShapeListEditor> editor_;
};

} // namespace

namespace {

enum class ColourPlace { gridDot, swatch, machineRow };

/** The kick pad's colour set in one undo step; drawn() is the red channel of the colour as `where` draws it. */
class DrumPadColourSurface : public Surface {
public:
    explicit DrumPadColourSurface(ColourPlace where)
        : where_(where) {
        synth::ui::RestoredColourGlide::setAnimateOffScreenForTest(true);
        id_ = canvas_.add(std::make_unique<DrumKitModule>(), 0, 0);
        canvas_.editor.updateComponents();
        card_ = canvas_.card(id_);
        const auto track = doc_.addTrack(synth::TrackKind::Midi, "Drums");
        const auto clip = doc_.addClip(track, 0.0, 8.0, "Beat 1");
        machine_.setTimelineDoc(&doc_);
        machine_.setUndoManager(&canvas_.undo);
        machine_.setSize(1000, 320);
        machine_.kitRowsProvider = [this](synth::ui::KitRows& rows) {
            rows = synth::ui::kitRowsFor(kit());
            return true;
        };
        machine_.openClip(clip);
    }
    ~DrumPadColourSurface() override { synth::ui::RestoredColourGlide::setAnimateOffScreenForTest(false); }

    void move() override {
        // A colour whose red is far from the old one.
        const auto to = juce::Colour::fromRGB(drawnColour().getRed() < 128 ? 255 : 0, 90, 200);
        synth::ui::setPadColoursUndoably(&canvas_.undo, &canvas_.engine.getGraph(), kit(), {0}, to.getARGB());
        refresh();
    }
    bool undo() override { return restore(false); }
    bool redo() override { return restore(true); }
    double drawn() const override { return drawnColour().getRed(); }
    bool gliding() const override { return const_cast<DrumPadColourSurface*>(this)->glide().isGliding(); }
    void stepTo(double elapsedMs) override { glide().stepForTest(elapsedMs); }
    bool repaintsWholeComponent() const override { return true; }
    juce::Component* paintedComponent() override {
        return where_ == ColourPlace::machineRow ? &machine_ : parts().component;
    }

private:
    DrumKitModule& kit() const {
        return *dynamic_cast<DrumKitModule*>(const_cast<cardbody_test::CardCanvas&>(canvas_).processor(id_));
    }
    DrumPadColourParts parts() const { return drumPadColourParts(*card_, where_ == ColourPlace::swatch); }
    synth::ui::RestoredColourGlide& glide() {
        return where_ == ColourPlace::machineRow ? machine_.colourGlide() : *parts().glide;
    }
    juce::Colour drawnColour() const {
        return where_ == ColourPlace::machineRow ? machine_.drawnRowColour(kit().pad(0).note) : parts().drawn();
    }
    void refresh() {
        card_->timerCallback();
        machine_.refreshKitRows();
    }
    bool restore(bool forward) {
        const bool did = forward ? canvas_.undo.redo() : canvas_.undo.undo();
        refresh();
        return did;
    }

    ColourPlace where_;
    cardbody_test::CardCanvas canvas_;
    synth::TimelineDoc doc_;
    synth::ui::DrumMachineComponent machine_;
    cardbody_test::NodeID id_;
    ModuleComponent* card_ = nullptr;
};

} // namespace

void appendDrumPadColourEntries(std::vector<Entry>& list) {
    list.push_back({"Drum pad colour (card grid dot)", false,
                    [] { return std::make_unique<DrumPadColourSurface>(ColourPlace::gridDot); }});
    list.push_back({"Drum pad colour (picked pad swatch)", false,
                    [] { return std::make_unique<DrumPadColourSurface>(ColourPlace::swatch); }});
    list.push_back({"Drum pad colour (drum machine row)", false,
                    [] { return std::make_unique<DrumPadColourSurface>(ColourPlace::machineRow); }});
}

void appendColourEntries(std::vector<Entry>& list) {
    list.push_back({"Morph map dot colour (module card)", false,
                    [] { return std::make_unique<DotColourSurface>(Where::cardMap); }});
    list.push_back({"Morph map dot colour (shape window)", false,
                    [] { return std::make_unique<DotColourSurface>(Where::windowMap); }});
    list.push_back(
        {"Shape window chip colour", false, [] { return std::make_unique<DotColourSurface>(Where::windowChip); }});
    appendTrackColourEntries(list);
    appendMarksColourEntries(list);
    appendGraphColourEntries(list);
    appendDrumPadColourEntries(list);
}

const std::vector<const char*>& colourSurfacesNotYetCovered() {
    // Shrink-only: never add. Each is a colour an undo or redo still snaps (file of its commit path).
    static const std::vector<const char*> gaps{};
    return gaps;
}

} // namespace undo_glide_test

// The colour picker's drum pad user.
namespace picker_colour_test {

namespace {

/** Two pads of different colours picked together: each pad's dot on the card, the picked pad's swatch and the drum
 *  machine's rows. */
class DrumPads : public PickerUser {
public:
    DrumPads() {
        id_ = canvas_.add(std::make_unique<DrumKitModule>(), 0, 0);
        canvas_.editor.updateComponents();
        card_ = canvas_.card(id_);
        const auto track = doc_.addTrack(synth::TrackKind::Midi, "Drums");
        const auto clip = doc_.addClip(track, 0.0, 8.0, "Beat 1");
        machine_.setTimelineDoc(&doc_);
        machine_.setUndoManager(&canvas_.undo);
        machine_.setSize(1000, 320);
        machine_.kitRowsProvider = [this](synth::ui::KitRows& rows) {
            rows = synth::ui::kitRowsFor(kit());
            return true;
        };
        machine_.openClip(clip);
        synth::ui::setPadColoursUndoably(nullptr, nullptr, kit(), {0}, 0xff209050);
        synth::ui::setPadColoursUndoably(nullptr, nullptr, kit(), {1}, 0xffd04060);
        refresh();
        for (const auto& place : shown())
            place.step(1000.0);
    }
    std::unique_ptr<juce::Component> openPicker() override {
        return synth::ui::buildPadColourPicker([this] { return &kit(); }, {0, 1}, &canvas_.undo,
                                               &canvas_.engine.getGraph(), nullptr, [this] { refresh(); });
    }
    void refresh() override {
        card_->timerCallback();
        machine_.refreshKitRows();
    }
    std::vector<Shown> shown() override {
        std::vector<Shown> out;
        for (int i = 0; i < 2; ++i) {
            const auto n = " " + std::to_string(i + 1);
            out.push_back({"grid dot" + n, [this, i] { return parts(false, i).drawn(); },
                           [this](double ms) { parts(false, 0).glide->stepForTest(ms); }});
            out.push_back({"machine row" + n, [this, i] { return machine_.drawnRowColour(kit().pad(i).note); },
                           [this](double ms) { machine_.colourGlide().stepForTest(ms); }});
        }
        out.push_back({"picked pad swatch", [this] { return parts(true, 0).drawn(); },
                       [this](double ms) { parts(true, 0).glide->stepForTest(ms); }});
        return out;
    }

private:
    DrumKitModule& kit() { return *dynamic_cast<DrumKitModule*>(canvas_.processor(id_)); }
    undo_glide_test::DrumPadColourParts parts(bool swatch, int pad) {
        return undo_glide_test::drumPadColourParts(*card_, swatch, pad);
    }

    OffScreenEases offScreen_;
    cardbody_test::CardCanvas canvas_;
    synth::TimelineDoc doc_;
    synth::ui::DrumMachineComponent machine_;
    cardbody_test::NodeID id_;
    ModuleComponent* card_ = nullptr;
};

} // namespace

void appendDrumPadUsers(std::vector<Entry>& list) {
    list.push_back({"Several drum pads", [] { return std::make_unique<DrumPads>(); }});
}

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

namespace {

std::unique_ptr<juce::Component> trackPicker(synth::TimelineDoc& doc, AppUndoManager& undo, synth::TrackId track) {
    synth::ui::TrackColourPickerContext context;
    context.doc = &doc;
    context.targets = {track};
    context.performEdit = [&](const std::function<void()>& edit) { undo.recordTimelineChange(doc, edit); };
    return synth::ui::buildTrackColourPicker(context, track);
}

/** An automation lane with an LFO routing under a track: the lane header's stripe and the modulator row's tag. */
class LaneRows : public PickerUser {
public:
    LaneRows() {
        h_.host.modulators.push_back(modulator_rows_test::lfoInfo("1"));
        track_ = h_.f.doc.addTrack(synth::TrackKind::Midi, "Bass");
        cutoff_ = h_.f.addLane(track_, "cutoff");
        h_.f.panel.setTrackAutomationExpanded(track_, true);
        for (const auto& place : shown())
            place.step(1000.0);
    }
    std::unique_ptr<juce::Component> openPicker() override { return trackPicker(h_.f.doc, h_.f.undo, track_); }
    std::vector<Shown> shown() override {
        return {{"lane header", [this] { return laneHeader()->colourGlide().drawn(0, resting()); },
                 [this](double ms) { laneHeader()->colourGlide().stepForTest(ms); }},
                {"modulator row", [this] { return row()->colourGlide().drawn(0, resting()); },
                 [this](double ms) { row()->colourGlide().stepForTest(ms); }}};
    }

private:
    juce::Colour resting() const {
        return synth::ui::resolveTrackColour(h_.f.doc.getTrack(track_)->colourArgb, 0, false);
    }
    synth::ui::AutomationLaneHeaderComponent* laneHeader() { return h_.f.panel.laneHeaderForTest(cutoff_); }
    synth::ui::ModulatorRow* row() { return h_.f.panel.getAutomationLanes().modulatorRowFor(cutoff_, 0); }

    OffScreenEases offScreen_;
    modulator_rows_test::HostedLanes h_;
    synth::TrackId track_;
    synth::LaneId cutoff_;
};

class RoutingPane
    : public PickerUser
    , private synth::TimelineDoc::Listener {
public:
    RoutingPane() {
        pane_.setDoc(&doc_);
        pane_.setUndoManager(&undo_);
        pane_.setSize(260, 400);
        track_ = doc_.addTrack(synth::TrackKind::Midi, "Lead");
        pane_.setTrack(track_);
        doc_.addListener(this);
    }
    ~RoutingPane() override { doc_.removeListener(this); }
    std::unique_ptr<juce::Component> openPicker() override { return trackPicker(doc_, undo_, track_); }
    std::vector<Shown> shown() override {
        return {{"pane stripe", [this] { return pane_.getDrawnColour(); },
                 [this](double ms) { pane_.colourGlide().stepForTest(ms); }}};
    }

private:
    void timelineChanged(const synth::TimelineDoc&) override { pane_.refresh(); }

    OffScreenEases offScreen_;
    synth::TimelineDoc doc_;
    AppUndoManager undo_;
    synth::ui::TimelineRoutingPane pane_;
    synth::TrackId track_;
};

class SectionBlock
    : public PickerUser
    , private synth::TimelineDoc::Listener {
public:
    SectionBlock() {
        f_.doc.addClip(f_.track, 0.0, 4.0, "Intro clip");
        f_.doc.makeSection(0.0, 8.0, "Intro", 0xff56D4C0, 0.5);
        f_.strip.refresh();
        placement_ = f_.doc.getPlacements().front().id;
        section_ = f_.doc.getPlacements().front().section;
        f_.doc.addListener(this);
    }
    ~SectionBlock() override { f_.doc.removeListener(this); }
    std::unique_ptr<juce::Component> openPicker() override { return f_.strip.createColourPickerForTest(placement_); }
    std::vector<Shown> shown() override {
        return {{"section block", [this] { return f_.strip.getDrawnSectionColour(section_); },
                 [this](double ms) { f_.strip.colourGlide().stepForTest(ms); }}};
    }

private:
    void timelineChanged(const synth::TimelineDoc&) override { f_.strip.refresh(); }

    OffScreenEases offScreen_;
    sectionstrip_test::StripFixture f_;
    synth::PlacementId placement_;
    synth::SectionId section_;
};

class RulerMarker
    : public PickerUser
    , private synth::TimelineDoc::Listener {
public:
    RulerMarker() {
        state_.pixelsPerBeat = 40.0;
        state_.firstVisibleBeat = 0.0;
        transport_.prepare(48000.0, 512);
        ruler_.setTransport(&transport_);
        ruler_.setTimelineDoc(&doc_);
        ruler_.setUndoManager(&undo_);
        ruler_.setSize(800, 48);
        marker_ = doc_.addMarker(2.0, "Intro", 0xff2288AA);
        ruler_.syncMarkerColours();
        doc_.addListener(this);
    }
    ~RulerMarker() override { doc_.removeListener(this); }
    std::unique_ptr<juce::Component> openPicker() override { return ruler_.createMarkerColourPickerForTest(marker_); }
    std::vector<Shown> shown() override {
        return {
            {"marker flag",
             [this] { return ruler_.getDrawnMarkerColour(marker_, juce::Colour(doc_.getMarker(marker_)->colourArgb)); },
             [this](double ms) { ruler_.colourGlide().stepForTest(ms); }}};
    }

private:
    void timelineChanged(const synth::TimelineDoc&) override { ruler_.syncMarkerColours(); }

    OffScreenEases offScreen_;
    synth::ui::TimelineViewState state_;
    synth::TransportService transport_;
    synth::TimelineDoc doc_;
    AppUndoManager undo_;
    synth::ui::TimelineRulerComponent ruler_{state_};
    synth::MarkerId marker_;
};

} // namespace

void appendTimelineUsers(std::vector<Entry>& list) {
    list.push_back({"Automation lane", [] { return std::make_unique<LaneRows>(); }});
    list.push_back({"Routing pane", [] { return std::make_unique<RoutingPane>(); }});
    list.push_back({"Section", [] { return std::make_unique<SectionBlock>(); }});
    list.push_back({"Ruler marker", [] { return std::make_unique<RulerMarker>(); }});
}

} // namespace picker_colour_test
