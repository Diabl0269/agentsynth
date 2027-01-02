// DrumKitCardTests.cpp
// The Drum Kit card with a recorded kit (DrumKitChrome): the instrument picker above the body, its list (drum kits
// only, plus "Synth drums"), a pick that makes every pad play the kit, the pad Decay that greys out while its pad
// plays a recording, the one-step undo of a load and a missing pack on the caption. The pads area itself:
// DrumKitPadsCardTests.cpp.
//
// Also the parked-dot clearance guard (ParkedDotClearance.*): every surface that carries a parked cable's dot keeps it
// the same margin in from its outer edge and clear of what it writes, in every theme; no pad name or tab title leaves
// its tile or tab. Kinds: layout-crowding (a dot sat against a border or a label), layout-overlap (a long name or title
// crossed a border or a dot).

#include "../../../Modules/Sampler/SamplerTestWavs.h"
#include "../CardBody/CardBodyTestHelpers.h"
#include "../CardBody/CardCanvas.h"
#include "../CardBody/TabbedCardLayouts.h"
#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "CardPopOutRoutes.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/LFOModule.h"
#include "Modules/MidiKeyboardModule.h"
#include "Modules/OscillatorModule.h"
#include "Modules/Pluck/PluckModule.h"
#include "Modules/Sampler/SoundPackLibrary.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/DrumSequencerLink.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadGrid.h"
#include "UI/Graph/ModuleComponent/ModuleComponentInternal.h"
#include "UI/Graph/ModuleComponent/ParkedDotMetrics.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include "UI/Layout/FollowKeyField.h"
#include "UI/Layout/ZoomFrozenCachedImage.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <map>

using namespace cardbody_test;
using namespace sampler_test;
using synth::ui::DrumKitChrome;
using synth::ui::DrumPadGrid;
using synth::ui::InstrumentPickerRow;
using synth::ui::ModMatrixPicker;

namespace {

constexpr double kRate = 44100.0;

// A pack root with the drum kit "acoustic-kit" (category Drums) and a piano that must not be offered to a drum kit.
struct PackRoot {
    PackRoot() {
        const auto pack = root.file("core");
        pack.createDirectory();
        writeWav(pack.getChildFile("kick.wav"), 8820, 1, kRate, [](int, int) { return 0.5f; });
        writeWav(pack.getChildFile("keys.wav"), 8820, 1, kRate, [](int, int) { return 0.3f; });
        pack.getChildFile("kit.sfz").replaceWithText("<region> sample=kick.wav lokey=35 hikey=36 pitch_keycenter=36\n");
        pack.getChildFile("piano.sfz").replaceWithText("<region> sample=keys.wav key=60\n");
        pack.getChildFile("pack.json")
            .replaceWithText(R"({"id":"core","name":"Core","instruments":[)"
                             R"({"id":"acoustic-kit","name":"Acoustic Kit","sfz":"kit.sfz","category":"Drums"},)"
                             R"({"id":"grand","name":"Grand Piano","sfz":"piano.sfz","category":"Keys"}]})");
        synth::sampler::SoundPackLibrary::setRootsForTests(std::vector<juce::File>{root.path()});
    }
    ~PackRoot() { synth::sampler::SoundPackLibrary::setRootsForTests(std::nullopt); }
    TempDir root;
};

struct Scene {
    CardCanvas canvas;
    NodeID id;

    Scene() {
        id = canvas.add(std::make_unique<DrumKitModule>(), 0, 0);
        canvas.editor.updateComponents();
    }
    DrumKitModule& kit() { return *dynamic_cast<DrumKitModule*>(canvas.processor(id)); }
    ModuleComponent& card() { return *canvas.card(id); }
    DrumKitChrome& chrome() { return *dynamic_cast<DrumKitChrome*>(card().getInstrumentChrome()); }
    void settle() { card().getCardBody()->flushPendingConditionUpdate(); }

    template <typename T>
    T* child(const juce::String& title) {
        for (auto* c : card().getChildren())
            if (auto* t = dynamic_cast<T*>(c); t != nullptr && t->getTitle() == title)
                return t;
        return nullptr;
    }
    bool shown(juce::Component* c) { return c != nullptr && c->isVisible(); }
};

std::unique_ptr<ModMatrixPicker> openPickerByKey(Scene& scene) {
    std::unique_ptr<ModMatrixPicker> list;
    InstrumentPickerRow::pickerHookForTest() = [&list](std::unique_ptr<ModMatrixPicker> p) { list = std::move(p); };
    scene.chrome().getRow().picker().keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    InstrumentPickerRow::pickerHookForTest() = nullptr;
    return list;
}

void choose(Scene& scene, const juce::String& search) {
    auto list = openPickerByKey(scene);
    ASSERT_NE(list, nullptr);
    list->setSearchTextForTest(search);
    list->sendKeyForTest(juce::KeyPress(juce::KeyPress::returnKey));
}

} // namespace

TEST(DrumKitCard, OnlyADrumKitCardGetsTheInstrumentChrome) {
    Scene scene;
    ASSERT_NE(dynamic_cast<DrumKitChrome*>(scene.card().getInstrumentChrome()), nullptr);
    CardCanvas other;
    const auto id = other.add(std::make_unique<OscillatorModule>(), 0, 0);
    other.editor.updateComponents();
    EXPECT_EQ(other.card(id)->getInstrumentChrome(), nullptr);
}

TEST(DrumKitCard, ThePickerIsATabStopWithANameAndATooltipAndSaysSynthDrumsWhenEmpty) {
    Scene scene;
    auto& picker = scene.chrome().getRow().picker();
    EXPECT_TRUE(picker.isVisible());
    EXPECT_TRUE(picker.getWantsKeyboardFocus());
    EXPECT_EQ(picker.getTitle(), "Instrument, synth drums");
    EXPECT_EQ(picker.getTooltip(), "Choose an instrument (Enter)");
    const auto tabbable = scene.card().createKeyboardFocusTraverser()->getAllComponents(&scene.card());
    EXPECT_NE(std::find(tabbable.begin(), tabbable.end(), &picker), tabbable.end());
    EXPECT_TRUE(scene.chrome().getRow().caption().isVisible());
    EXPECT_FALSE(scene.chrome().getRow().caption().getText().isEmpty());
    EXPECT_TRUE(scene.card().getLocalBounds().contains(picker.getBounds()));
}

TEST(DrumKitCard, TheListOffersDrumKitsOnlyPlusSynthDrumsAndTheFileLoaders) {
    PackRoot packs;
    Scene scene;
    auto list = openPickerByKey(scene);
    ASSERT_NE(list, nullptr);
    EXPECT_EQ(list->getVisibleRowNamesForTest(),
              (std::vector<juce::String>{"Built in", "Synth drums", "Acoustic Kit", "Your files",
                                         "Load an instrument file (.sfz)...", "Load recordings...", "Get more",
                                         "Get more sounds..."}));
}

TEST(DrumKitCard, TheListSaysSoWhenNoDrumKitIsInstalled) {
    TempDir empty;
    synth::sampler::SoundPackLibrary::setRootsForTests(std::vector<juce::File>{empty.path()});
    Scene scene;
    auto list = openPickerByKey(scene);
    ASSERT_NE(list, nullptr);
    const auto rows = list->getVisibleItemTextsForTest();
    ASSERT_GE(rows.size(), 2u);
    EXPECT_EQ(rows[0], "Synth drums");
    EXPECT_EQ(rows[1], "No drums installed yet");
    EXPECT_FALSE(list->isVisibleItemPickableForTest(1));
    synth::sampler::SoundPackLibrary::setRootsForTests(std::nullopt);
}

TEST(DrumKitCard, PickingAKitLoadsItAndPickingSynthDrumsClearsIt) {
    PackRoot packs;
    Scene scene;
    choose(scene, "acoustic");
    EXPECT_EQ(scene.kit().getInstrumentName(), "Acoustic Kit");
    EXPECT_TRUE(scene.kit().hasRecordedKit());
    EXPECT_EQ(scene.chrome().getRow().picker().getTitle(), "Instrument, Acoustic Kit");

    auto list = openPickerByKey(scene);
    ASSERT_NE(list, nullptr);
    list->setSearchTextForTest("synth");
    EXPECT_EQ(list->getVisibleItemTextsForTest(), (std::vector<juce::String>{"Synth drums"}));
    list->sendKeyForTest(juce::KeyPress(juce::KeyPress::returnKey));
    list.reset();
    EXPECT_FALSE(scene.kit().hasRecordedKit());
    EXPECT_EQ(scene.kit().getInstrumentName(), "");
    EXPECT_EQ(scene.chrome().getRow().picker().getTitle(), "Instrument, synth drums");
}

TEST(DrumKitCard, EachKitLoadAndEachClearIsOneUndoStep) {
    PackRoot packs;
    Scene scene;
    choose(scene, "acoustic");
    ASSERT_TRUE(scene.kit().hasRecordedKit());
    choose(scene, "synth");
    ASSERT_FALSE(scene.kit().hasRecordedKit());

    ASSERT_TRUE(scene.canvas.undo.undo());
    EXPECT_EQ(scene.kit().getInstrumentName(), "Acoustic Kit") << "the clear is undone alone";
    ASSERT_TRUE(scene.canvas.undo.undo());
    EXPECT_FALSE(scene.kit().hasRecordedKit()) << "and the load is the step before it";
    EXPECT_FALSE(scene.canvas.undo.undo());
    ASSERT_TRUE(scene.canvas.undo.redo());
    EXPECT_TRUE(scene.kit().hasRecordedKit());
}

TEST(DrumKitCard, PickingAKitMakesEveryPadPlayItWithoutResizingTheCard) {
    PackRoot packs;
    Scene scene;
    const auto size = scene.card().getBounds();
    auto pad = scene.kit().pad(0);
    pad.kind = synth::drums::PadKind::BuiltIn;
    ASSERT_TRUE(scene.kit().setPad(0, pad));
    for (const char* group : {"Kick", "Snare", "Hat"})
        EXPECT_EQ(scene.child<juce::ToggleButton>(juce::String(group) + " recorded"), nullptr)
            << "the pads replace the Recorded switches";

    choose(scene, "acoustic");
    EXPECT_EQ(scene.kit().pad(0).kind, synth::drums::PadKind::Kit);
    EXPECT_TRUE(scene.kit().padPlaysRecording(0));
    EXPECT_EQ(scene.card().getBounds(), size) << "a kit never resizes the card";
    EXPECT_TRUE(scene.chrome().getRow().caption().getText().startsWith("Recordings on 1 of 8 pads"))
        << scene.chrome().getRow().caption().getText();

    ASSERT_TRUE(scene.canvas.undo.undo());
    EXPECT_EQ(scene.kit().pad(0).kind, synth::drums::PadKind::BuiltIn) << "the fill is part of the load's undo step";
}

TEST(DrumKitCard, EveryNewControlHasAnAccessibleNameAndATooltip) {
    PackRoot packs;
    Scene scene;
    choose(scene, "acoustic");
    scene.settle();
    auto& row = scene.chrome().getRow();
    EXPECT_FALSE(row.picker().getTitle().isEmpty());
    EXPECT_FALSE(row.picker().getTooltip().isEmpty());
    auto& pads = scene.chrome().getPads();
    EXPECT_FALSE(pads.stepper().getTitle().isEmpty());
    EXPECT_FALSE(pads.stepper().getTooltip().isEmpty());
    EXPECT_FALSE(pads.grid().getTitle().isEmpty());
    EXPECT_FALSE(pads.grid().getTooltip().isEmpty());
    auto& controls = pads.controls();
    EXPECT_TRUE(controls.noteStepper().getTooltip().contains("plays when this key arrives"));
    EXPECT_EQ(controls.noteStepper().getTitle(), "Trigger key for " + scene.kit().pad(pads.grid().picked()).name);
    EXPECT_TRUE(controls.tuneKeyField().getTooltip().contains("Tune snaps to this key"));
    EXPECT_EQ(controls.tuneKeyField().getTitle(), "Tune scale, own key");
}

TEST(DrumKitCard, APadDecayGreysOutWhileThePadPlaysARecording) {
    PackRoot packs;
    Scene scene;
    auto& decay = scene.chrome().getPads().controls().knob(DrumKitModule::PadParam::Decay);
    EXPECT_FALSE(synth::theme::AppLookAndFeel::paintsDimmed(decay));

    choose(scene, "acoustic");
    scene.card().timerCallback();
    EXPECT_TRUE(synth::theme::AppLookAndFeel::paintsDimmed(decay)) << "the kick plays its recording";
    EXPECT_TRUE(decay.isEnabled()) << "it stays operable, like every dimmed control";

    findParameterByID(&scene.kit(), "kickRecorded")->setValueNotifyingHost(0.0f);
    scene.card().timerCallback();
    EXPECT_FALSE(synth::theme::AppLookAndFeel::paintsDimmed(decay)) << "the synth kick uses it";
}

TEST(DrumKitCard, AMissingPackShowsItsMessageOnTheCaptionAndKeepsTheReference) {
    TempDir empty;
    synth::sampler::SoundPackLibrary::setRootsForTests(std::vector<juce::File>{empty.path()});
    {
        Scene scene;
        auto* state = new juce::DynamicObject();
        state->setProperty("instrumentPack", "core/acoustic-kit");
        scene.kit().setExtraState(juce::var(state));
        scene.card().timerCallback();
        const auto& caption = scene.chrome().getRow().caption();
        EXPECT_TRUE(caption.getText().contains("core/acoustic-kit")) << caption.getText();
        EXPECT_TRUE(caption.getText().contains("not found")) << caption.getText();
        EXPECT_EQ(scene.kit().getExtraState()["instrumentPack"].toString(), "core/acoustic-kit");
    }
    synth::sampler::SoundPackLibrary::setRootsForTests(std::nullopt);
}

TEST(DrumKitCard, TheCardSizeMatchesItsEstimate) {
    Scene scene;
    const auto estimate = GraphEditor::estimateModuleSize("Drum Kit");
    EXPECT_EQ(estimate.x, scene.card().getWidth());
    EXPECT_EQ(estimate.y, scene.card().getHeight());
}

TEST(DrumKitCard, TheDrumMachineButtonIsLiveWithNoTrackAndSaysWhatAPressDoes) {
    Scene scene;
    auto& button = scene.chrome().getDrumMachineButton();
    EXPECT_TRUE(button.isVisible());
    EXPECT_EQ(button.getTitle(), "Drum machine");
    EXPECT_TRUE(button.isEnabled());
    EXPECT_TRUE(button.getTooltip().contains("Add a Drum Sequencer")) << button.getTooltip();

    scene.canvas.editor.drumKit.hasTrack = [](NodeID) { return true; };
    scene.chrome().refreshDrumMachineButton();
    EXPECT_TRUE(button.getTooltip().contains("at the playhead")) << button.getTooltip();
}

TEST(DrumKitCard, TheDrumMachineButtonOpensTheGridForThisKitWhenATrackPlaysIt) {
    Scene scene;
    NodeID opened;
    scene.canvas.editor.drumKit.hasTrack = [](NodeID) { return true; };
    scene.canvas.editor.drumKit.openDrumMachine = [&opened](NodeID n) { opened = n; };
    scene.chrome().refreshDrumMachineButton();
    auto& button = scene.chrome().getDrumMachineButton();
    EXPECT_TRUE(button.isEnabled());
    EXPECT_FALSE(button.getTooltip().isEmpty());
    EXPECT_TRUE(button.getWantsKeyboardFocus());
    std::vector<juce::String> rows;
    scene.chrome().showMenuHook = [&rows](juce::PopupMenu& menu) {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            rows.push_back(it.getItem().text);
    };
    button.onClick();
    EXPECT_EQ(rows, (std::vector<juce::String>{"Open the drum machine", "Add a Drum Sequencer"}));
    EXPECT_EQ(opened, NodeID{}) << "nothing happens until a row is picked";
    scene.chrome().choose(DrumKitChrome::kOpenGridItem);
    EXPECT_EQ(opened, scene.id);
}

// The button, a double-click and the card's editor key all offer the menu; its preselected row is the drum machine.
TEST(CardPopOutRoutes, DrumKitWithATrackOpensItsDrumMachine) {
    Scene scene;
    juce::StringArray opened;
    scene.canvas.editor.drumKit.hasTrack = [](NodeID) { return true; };
    scene.canvas.editor.drumKit.openDrumMachine = [&opened](NodeID) { opened.add("drums"); };
    scene.chrome().showMenuHook = [&scene](juce::PopupMenu&) { scene.chrome().choose(DrumKitChrome::kOpenGridItem); };
    card_routes_test::expectThreeRoutes(scene.canvas, scene.id, opened, [] {}, "drums");
}

TEST(DrumKitCard, AKitATrackPlaysCanStillGetADrumSequencer) {
    Scene scene;
    auto& graph = scene.canvas.engine.getGraph();
    const auto source = scene.canvas.add(std::make_unique<MidiKeyboardModule>(), 600, 0);
    constexpr int midi = juce::AudioProcessorGraph::midiChannelIndex;
    ASSERT_TRUE(graph.addConnection({{source, midi}, {scene.id, midi}}));
    scene.canvas.editor.drumKit.hasTrack = [](NodeID) { return true; };
    scene.chrome().refreshDrumMachineButton();
    const auto before = graph.getNodes().size();

    scene.chrome().choose(DrumKitChrome::kSequencerItem);

    const auto sequencer = synth::ui::drumSequencerPlaying(graph, scene.id);
    ASSERT_NE(sequencer, NodeID{});
    EXPECT_EQ(graph.getNodes().size(), before + 1);
    EXPECT_TRUE(graph.isConnected({{source, midi}, {scene.id, midi}})) << "what already played the kit still does";
    scene.chrome().choose(DrumKitChrome::kSequencerItem);
    EXPECT_EQ(graph.getNodes().size(), before + 1) << "a second pick only goes there";
}

// Regression test for FRO1142: a kick that lifts the card's level past the LED threshold used to repaint the whole
// card, so the cache re-rastered every pad, knob and label on each hit of a playing song and the card flickered. Only
// the header's activity LED reads the level, so only it is repainted.
TEST(DrumKitCard, AKickCrossingTheLevelThresholdRepaintsOnlyTheActivityLed) {
    Scene scene;
    scene.kit().enableVisualBuffer(true);
    auto& card = scene.card();
    auto* cache = dynamic_cast<synth::ui::ZoomFrozenCachedImage*>(card.getCachedComponentImage());
    ASSERT_NE(cache, nullptr);
    card.timerCallback(); // the first tick settles the card's own state
    juce::Image target(juce::Image::ARGB, card.getWidth(), card.getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics g(target);
        cache->paint(g);
    }
    ASSERT_EQ(cache->getStaleAreaForTest(), 0);

    scene.kit().getVisualBuffer()->pushConstant(0.5f, VisualBuffer::DEFAULT_SIZE); // the kick
    card.timerCallback();

    const int stale = cache->getStaleAreaForTest();
    EXPECT_GT(stale, 0) << "the LED itself is repainted";
    EXPECT_LE(stale, detail::activityLedArea().getWidth() * detail::activityLedArea().getHeight());
}

// A loud steady signal pins the LED at full alpha, so a level that jitters between 0.6 and 0.9 changes nothing drawn.
TEST(DrumKitCard, ALoudSteadySignalThatJittersRepaintsNoActivityLed) {
    Scene scene;
    scene.kit().enableVisualBuffer(true);
    auto& card = scene.card();
    auto* cache = dynamic_cast<synth::ui::ZoomFrozenCachedImage*>(card.getCachedComponentImage());
    ASSERT_NE(cache, nullptr);
    auto settle = [&] {
        juce::Image target(juce::Image::ARGB, card.getWidth(), card.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(target);
        cache->paint(g);
    };
    card.timerCallback();
    settle();
    auto* vb = scene.kit().getVisualBuffer();
    vb->pushConstant(0.7f, VisualBuffer::DEFAULT_SIZE);
    card.timerCallback();
    EXPECT_GT(cache->getStaleAreaForTest(), 0) << "the dot turning on repaints";
    settle();
    for (const float level : {0.9f, 0.6f, 0.85f, 0.65f, 0.9f, 0.6f}) {
        vb->pushConstant(level, VisualBuffer::DEFAULT_SIZE);
        card.timerCallback();
        EXPECT_EQ(cache->getStaleAreaForTest(), 0) << "level " << level;
    }
    vb->pushConstant(0.0f, VisualBuffer::DEFAULT_SIZE);
    card.timerCallback();
    const int stale = cache->getStaleAreaForTest();
    EXPECT_GT(stale, 0) << "the dot turning off repaints";
    EXPECT_LE(stale, detail::activityLedArea().getWidth() * detail::activityLedArea().getHeight());
}

// Declared here, not included: BuiltInThemes.h is at the header-reach cap and one more includer pushes it over.
namespace synth::theme {
std::vector<Theme> builtInThemes();
}

namespace {

constexpr float kDot = ModuleComponent::kKnobLandingDotDiameter;
constexpr const char* kLongPadName = "Extremely long cowbell and clap layer";
constexpr const char* kLongTabTitle = "Pick Position and Hardness";

// One dotted surface: its outer rectangle, the dot's centre, and the rectangles it writes in (all in canvas space).
struct Surface {
    juce::String what;
    juce::Rectangle<float> outer;
    juce::Point<float> dot;
    std::vector<std::pair<juce::String, juce::Rectangle<float>>> content;
};

float textWidth(const juce::String& text, float height) {
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(juce::Font(juce::FontOptions(height)), text, 0.0f, 0.0f);
    return glyphs.getBoundingBox(0, -1, true).getWidth();
}

std::map<int, GraphEditor::VisibleCable> cablesTo(CardCanvas& canvas, NodeID card) {
    std::map<int, GraphEditor::VisibleCable> out;
    for (const auto& c : canvas.editor.buildVisibleCables())
        if (c.destNodeId == card.uid)
            out[c.destChannel] = c;
    return out;
}

int channelOf(ModuleBase& module, const juce::String& paramId) {
    for (const auto& t : module.getModulationTargets())
        if (t.paramId == paramId)
            return t.channelIndex;
    return -1;
}

void routeLfoTo(CardCanvas& canvas, NodeID card, int channel, int y) {
    const auto lfo = canvas.add(std::make_unique<LFOModule>(), 0, y);
    canvas.engine.addModRouting(lfo, 0, card, channel);
}

// A Drum Kit of `padCount` pads with a cable on the Kick's Level and the Snare picked (so the Kick's parks on its
// tile); the Kick's name is long.
std::vector<Surface> padSurfacesFor(CardCanvas& canvas, int padCount) {
    auto kit = std::make_unique<DrumKitModule>();
    auto* kitPtr = kit.get();
    kitPtr->setPadCount(padCount);
    auto kick = kitPtr->pad(0);
    kick.name = kLongPadName;
    kitPtr->setPad(0, kick);
    const auto id = canvas.add(std::move(kit), 700, 0);
    routeLfoTo(canvas, id, kitPtr->bindModSlot("pad1Level"), 0);
    canvas.editor.updateComponents();
    canvas.editor.timerCallback();
    auto* card = canvas.card(id);
    auto& grid = dynamic_cast<DrumKitChrome*>(card->getInstrumentChrome())->getPads().grid();
    grid.mouseDown(makeModuleClickWithMods(grid, grid.padBounds(1).getCentre(),
                                           juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
    canvas.editor.updateComponents();
    canvas.editor.timerCallback();

    std::vector<Surface> out;
    const auto cables = cablesTo(canvas, id);
    for (const auto& [channel, cable] : cables) {
        if (!cable.parkedEnd)
            continue;
        const auto tile = card->getLocalArea(&grid, grid.padBounds(0)).toFloat() + card->getPosition().toFloat();
        const auto local = tile.toNearestInt().withZeroOrigin();
        Surface s{padCount > DrumPadGrid::kTallPadLimit ? "short pad tile" : "pad tile", tile, cable.p2, {}};
        // The name's letters: 12 px centred in the 14 px name box, clear of its top and bottom pixel.
        s.content.push_back(
            {"pad name", (DrumPadGrid::nameBounds(local).toFloat().reduced(0.0f, 1.0f) + tile.getPosition())});
        s.content.push_back({"tile colour dot", DrumPadGrid::colourDotBounds(local) + tile.getPosition()});
        out.push_back(s);
    }
    return out;
}

std::vector<Surface> padSurfaces(CardCanvas& canvas) { return padSurfacesFor(canvas, 8); }
std::vector<Surface> shortPadSurfaces(CardCanvas& canvas) { return padSurfacesFor(canvas, 20); }

// A Pluck whose card has String, Pick (long title) and Tune tabs, a cable on a knob of each of the first two, and the
// Tune tab shown, so both park on their tab buttons.
std::vector<Surface> tabSurfaces(CardCanvas& canvas) {
    auto layout = tabbedLayout("Pluck");
    layout.sections[2].title = juce::String(kLongTabTitle);
    auto pluck = std::make_unique<PluckModule>();
    auto* module = pluck.get();
    const auto id = canvas.add(std::move(pluck), 700, 0, layout);
    routeLfoTo(canvas, id, channelOf(*module, "decay"), 0);
    routeLfoTo(canvas, id, channelOf(*module, "pickPosition"), 300);
    canvas.editor.updateComponents();
    canvas.editor.timerCallback();
    auto* card = canvas.card(id);
    auto* body = card->getCardBody();
    body->selectTab(0, 2);
    canvas.editor.timerCallback();

    std::vector<Surface> out;
    const auto cables = cablesTo(canvas, id);
    for (const auto* param : {"decay", "pickPosition"}) {
        const auto cable = cables.at(channelOf(*module, param));
        auto* knob = body->findWidget(param);
        auto* tab = dynamic_cast<juce::TextButton*>(body->tabButtonOf(*knob));
        if (!cable.parkedEnd || tab == nullptr)
            continue;
        const auto toCanvas = [&](juce::Rectangle<int> r) {
            return card->getLocalArea(tab, r).toFloat() + card->getPosition().toFloat();
        };
        Surface s{"tab " + tab->getButtonText(), toCanvas(tab->getLocalBounds()), cable.p2, {}};
        const auto area = toCanvas(synth::theme::AppLookAndFeel::textButtonLabelArea(*tab));
        const float width = juce::jmin(area.getWidth(), textWidth(tab->getButtonText(), 13.0f));
        s.content.push_back(
            {"tab title",
             juce::Rectangle<float>(width, area.getHeight()).withCentre(area.getCentre()).withY(area.getY())});
        out.push_back(s);
    }
    return out;
}

void expectClear(const Surface& s) {
    SCOPED_TRACE(s.what.toStdString());
    const float radius = kDot * 0.5f;
    const auto dot = juce::Rectangle<float>(s.dot.x - radius, s.dot.y - radius, kDot, kDot);
    EXPECT_NEAR(s.outer.getRight() - dot.getRight(), synth::ui::kParkedEdgeMargin, 0.5f)
        << "the dot stands 10 px in from the outer right edge";
    EXPECT_NEAR(s.dot.y, s.outer.getCentreY(), 0.5f) << "and on its vertical middle";
    EXPECT_TRUE(s.outer.reduced(1.0f).contains(dot)) << "the whole dot lies inside the border";
    for (const auto& [name, rect] : s.content) {
        SCOPED_TRACE(name.toStdString());
        EXPECT_FALSE(dot.expanded(1.0f).intersects(rect)) << "the dot never touches it";
    }
}

} // namespace

// Regression test for FRO2528: the dot stood 5.5 px in, against the border and the name or title beside it.
TEST(ParkedDotClearance, EveryDottedSurfaceKeepsItsMarginAndClearsItsLabelInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        SCOPED_TRACE(theme.name.toStdString());
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        for (auto build : {&padSurfaces, &shortPadSurfaces, &tabSurfaces}) {
            CardCanvas canvas;
            canvas.editor.setLookAndFeel(&lookAndFeel);
            const auto surfaces = build(canvas);
            ASSERT_FALSE(surfaces.empty()) << "a parked cable on each kind of surface";
            for (const auto& surface : surfaces)
                expectClear(surface);
            canvas.editor.setLookAndFeel(nullptr);
        }
    }
}

// Regression test for FRO2596: the pad's dot moved to the tile's right edge, middle, so it must not reach the tile's
// top band: the colour dot at the left or the kind mark at the right, on a tall tile or a short one.
TEST(ParkedDotClearance, PadDotKeepsOffTheColourDotAndKindMarkOnTallAndShortTiles) {
    for (const int height : {DrumPadGrid::kTallPad, DrumPadGrid::kShortPad}) {
        SCOPED_TRACE(height);
        const juce::Rectangle<int> tile(0, 0, 90, height);
        const auto dot = DrumPadGrid::parkedDotBounds(tile);
        EXPECT_NEAR(dot.getCentreY(), (float)tile.getCentreY(), 0.5f);
        EXPECT_NEAR((float)tile.getRight() - dot.getRight(), synth::ui::kParkedEdgeMargin, 0.01f);
        EXPECT_FALSE(dot.intersects(DrumPadGrid::colourDotBounds(tile))) << "off the colour dot";
        EXPECT_FALSE(dot.intersects(DrumPadGrid::kindMarkBounds(tile, false))) << "off the file's wave mark";
        EXPECT_FALSE(dot.intersects(DrumPadGrid::kindMarkBounds(tile, true))) << "off the instrument's keys mark";
        EXPECT_FALSE(dot.expanded(1.0f).intersects(DrumPadGrid::nameBounds(tile).toFloat().reduced(0.0f, 1.0f)))
            << "off the name's letters";
        if (height == DrumPadGrid::kTallPad)
            EXPECT_GT((float)DrumPadGrid::nameBounds(tile).getRight(), dot.getRight())
                << "a tall tile keeps the name's full width: the dot passes above its letters";
    }
}

namespace {

// The box of pixels in `a` that differ from `b` within `area` (empty when none).
juce::Rectangle<int> differingBox(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> area) {
    juce::Rectangle<int> box;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                box = box.isEmpty() ? juce::Rectangle<int>(x, y, 1, 1) : box.getUnion({x, y, 1, 1});
    return box;
}

juce::Image paintOf(juce::Component& c) {
    juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    c.paintEntireComponent(g, false);
    return image;
}

} // namespace

// Regression test for FRO2534: text in a pad tile or a tab has to stay inside its field, however long it is.
TEST(ParkedDotClearance, NoPadNameOrTabTitleLeavesItsTileOrTabInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        SCOPED_TRACE(theme.name.toStdString());
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);

        // Pad names: a grid painted with its names, against the same grid with every name empty.
        {
            CardCanvas canvas;
            canvas.editor.setLookAndFeel(&lookAndFeel);
            auto kit = std::make_unique<DrumKitModule>();
            auto* kitPtr = kit.get();
            auto first = kitPtr->pad(0);
            first.name = kLongPadName;
            kitPtr->setPad(0, first);
            const auto id = canvas.add(std::move(kit), 700, 0);
            canvas.editor.updateComponents();
            auto& grid = dynamic_cast<DrumKitChrome*>(canvas.card(id)->getInstrumentChrome())->getPads().grid();
            const auto withNames = paintOf(grid);
            for (int i = 0; i < 8; ++i) {
                auto pad = kitPtr->pad(i);
                pad.name = "";
                kitPtr->setPad(i, pad);
            }
            const auto bare = paintOf(grid);
            for (int i = 0; i < 8; ++i) {
                const auto tile = grid.padBounds(i);
                const auto ink = differingBox(withNames, bare, tile);
                EXPECT_FALSE(ink.isEmpty()) << "pad " << i << " paints its name";
                EXPECT_TRUE(DrumPadGrid::nameBounds(tile).expanded(0, 1).contains(ink))
                    << "pad " << i << "'s name stays in its name box, inside the tile";
            }
            canvas.editor.setLookAndFeel(nullptr);
        }

        // Tab titles: a strip with its titles, against the same strip with none.
        {
            const juce::StringArray titles{"String", kLongTabTitle, "Tune"};
            synth::ui::CardSegmentedSwitch strip("Control tabs", titles);
            synth::ui::CardSegmentedSwitch empty("Control tabs", {"", "", ""});
            const int clear = (int)(synth::ui::kParkedEdgeMargin + kDot) + 6;
            for (auto* s : {&strip, &empty}) {
                s->setLookAndFeel(&lookAndFeel);
                s->setLabelClearRight(clear);
                for (int i = 0; i < s->getNumSegments(); ++i)
                    s->setSegmentDotParked(i, true); // a dot on every tab: each title keeps clear of it
                s->setSize(232, 24);
                s->setSelectedIndex(0, juce::dontSendNotification);
            }
            const auto withTitles = paintOf(strip);
            const auto without = paintOf(empty);
            for (int i = 0; i < strip.getNumSegments(); ++i) {
                SCOPED_TRACE(titles[i].toStdString());
                auto* segment = dynamic_cast<juce::TextButton*>(strip.getSegment(i));
                const auto area = synth::theme::AppLookAndFeel::textButtonLabelArea(*segment) + segment->getPosition();
                const auto ink = differingBox(withTitles, without, segment->getBounds().reduced(1));
                EXPECT_FALSE(ink.isEmpty());
                EXPECT_TRUE(area.expanded(0, 1).contains(ink)) << "the title stays in its label area";
                // One pixel of slack: a glyph's anti-aliased edge can bleed a pixel past its layout box on some
                // platforms.
                EXPECT_GE(segment->getRight() - ink.getRight(), clear - 1)
                    << "and clear of the dot's room at the tab's right";
            }
            strip.setLookAndFeel(nullptr);
            empty.setLookAndFeel(nullptr);
        }
    }
}

TEST(DrumKitCard, APickedPadColourSurvivesAKitSwapAndGoesWithADuplicate) {
    PackRoot packs;
    Scene scene;
    constexpr std::uint32_t kPink = 0xffff2288;
    ASSERT_TRUE(scene.kit().setPadColour(1, kPink));
    choose(scene, "acoustic");
    EXPECT_EQ(scene.kit().pad(1).colour, kPink) << "a kit changes what a pad plays, never its colour";
    choose(scene, "synth");
    EXPECT_EQ(scene.kit().pad(1).colour, kPink);

    DrumKitModule copy;
    copy.setExtraState(scene.kit().getExtraState()); // what duplicating the module carries over
    EXPECT_EQ(copy.pad(1).colour, kPink);
}
