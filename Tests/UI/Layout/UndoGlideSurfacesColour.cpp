// UndoGlideSurfacesColour.cpp -- the registry fixtures for a colour changed through its real commit path: the morph
// map's dot colour (the card's map and the shape window's) and the shape window's chips. drawn() is the red channel
// (0..255) of the colour as drawn; the two colours differ in red by construction (docs/layout/undo-glide.md).
#include "../Graph/CardBody/CardCanvas.h"
#include "../ModuleViews/ShapeEditor/ShapeEditorTestHelpers.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "PickerColourSurfaces.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadColour.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/ShapeListEditor.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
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

} // namespace picker_colour_test
