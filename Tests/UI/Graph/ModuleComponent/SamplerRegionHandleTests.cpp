// SamplerRegionHandleTests.cpp
// The Sampler card's Start and End handles on the waveform: where they can be grabbed, the drag (with the
// zero-crossing settle and Command), undo and Esc, the keys, Tab order, the card's menu and width, and a layout saved
// while Start and End were knobs. Everything goes through the real card and the real mouse and key handlers.

#include "../../../Modules/Sampler/SamplerTestWavs.h"
#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "../CardBody/CardBodyTestHelpers.h"
#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "Modules/LFOModule.h"
#include "Modules/SamplerModule.h"
#include "TestPaths.h"
#include "UI/Graph/CardBody/CardBodyPlan.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardBody/ModuleCardLayoutResolver.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/GraphEditor/CableEndGlide.h"
#include "UI/Graph/GraphEditor/GraphEditorPaintMemo.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/GrainPicture.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SampleRegionHandle.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerChrome.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ZoomFrozenCachedImage.h"

using namespace cardbody_test;
using synth::ui::SamplerChrome;
using synth::ui::SampleRegionHandle;
using Edge = SampleRegionHandle::Edge;

namespace {

constexpr int kFrames = 44100;
const juce::ModifierKeys kLeft(juce::ModifierKeys::leftButtonModifier);

struct Scene {
    CardCanvas canvas;
    NodeID id;

    explicit Scene(bool withSample = true) {
        id = canvas.add(std::make_unique<SamplerModule>(), 0, 0);
        canvas.editor.updateComponents();
        if (withSample) {
            sampler().installSample(
                sampler_test::makeSample(kFrames, 1, 44100.0,
                                         [](int, int i) { return 0.5f * std::sin((float)i * 0.0314159f + 0.1f); }),
                false);
            chrome().poll();
        }
    }
    SamplerModule& sampler() { return *dynamic_cast<SamplerModule*>(canvas.processor(id)); }
    ModuleComponent& card() { return *canvas.card(id); }
    SamplerChrome& chrome() { return *dynamic_cast<SamplerChrome*>(card().getInstrumentChrome()); }
    SampleRegionHandle& start() { return chrome().getStartHandle(); }
    SampleRegionHandle& end() { return chrome().getEndHandle(); }

    float value(const char* paramId) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&sampler(), paramId));
        return p->convertFrom0to1(p->getValue());
    }
    void set(const char* paramId, float v) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&sampler(), paramId));
        p->setValueNotifyingHost(p->convertTo0to1(v));
        start().syncPosition();
        end().syncPosition();
    }
};

juce::Point<float> onTrack(SampleRegionHandle& handle, double proportion, float y) {
    return {handle.xFor(proportion), (float)handle.getTrack().getY() + y};
}

juce::MouseEvent at(SampleRegionHandle& handle, juce::Point<float> inCard, juce::ModifierKeys mods) {
    return mouseAt(handle, inCard - handle.getPosition().toFloat(), mods);
}

// Press on the handle at height `y`, drag its line to `proportion`, release.
void drag(SampleRegionHandle& handle, double proportion, float y, juce::ModifierKeys mods = kLeft) {
    const auto from = juce::Point<float>(handle.lineX(), (float)handle.getTrack().getY() + y);
    handle.mouseDown(at(handle, from, mods));
    handle.mouseDrag(at(handle, onTrack(handle, proportion, y), mods));
    handle.mouseUp(at(handle, onTrack(handle, proportion, y), mods));
}

bool press(SampleRegionHandle& handle, int code, juce::ModifierKeys mods = {}) {
    return handle.keyPressed(juce::KeyPress(code, mods, 0));
}

// Which handle the card would give a press at (proportion, y) to.
SampleRegionHandle* handleAt(Scene& scene, double proportion, float y) {
    const auto point = onTrack(scene.start(), proportion, y).toInt();
    return dynamic_cast<SampleRegionHandle*>(scene.card().getComponentAt(point));
}

} // namespace

TEST(SamplerRegionHandle, ReplaceTheTwoKnobsAndShowOnlyWithASample) {
    Scene empty(false);
    EXPECT_FALSE(empty.start().isVisible());
    EXPECT_FALSE(empty.end().isVisible());

    Scene scene;
    EXPECT_TRUE(scene.start().isVisible());
    EXPECT_TRUE(scene.end().isVisible());
    int named = 0;
    for (auto* child : scene.card().getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(child);
            slider != nullptr && (slider->getTitle() == "Start" || slider->getTitle() == "End")) {
            EXPECT_NE(dynamic_cast<SampleRegionHandle*>(slider), nullptr) << "no knob left for " << slider->getTitle();
            ++named;
        }
    EXPECT_EQ(named, 2);
    EXPECT_FALSE(scene.start().getTooltip().isEmpty());

    auto* mode = findParameterByID(&scene.sampler(), "playMode");
    mode->setValueNotifyingHost(1.0f);
    scene.card().getCardBody()->flushPendingConditionUpdate();
    EXPECT_FALSE(scene.start().isVisible()) << "Instrument mode has no wave";
    EXPECT_FALSE(scene.end().isVisible());
}

TEST(SamplerRegionHandle, AFlagOrTheWholeLineGrabsUnlessTheLinesOverlapThenOnlyTheFlags) {
    Scene scene;
    scene.set("start", 0.25f);
    scene.set("end", 0.75f);
    const float height = (float)scene.start().getTrack().getHeight();
    for (const float y : {4.0f, height * 0.5f, height - 2.0f}) {
        EXPECT_EQ(handleAt(scene, 0.25, y), &scene.start()) << y;
        EXPECT_EQ(handleAt(scene, 0.75, y), &scene.end()) << y;
    }
    EXPECT_EQ(handleAt(scene, 0.5, height * 0.5f), nullptr);

    scene.set("start", 0.5f);
    scene.set("end", 0.5f);
    EXPECT_EQ(handleAt(scene, 0.5, 4.0f), &scene.start());
    EXPECT_EQ(handleAt(scene, 0.5, height - 4.0f), &scene.end());
    EXPECT_EQ(handleAt(scene, 0.5, height * 0.5f), nullptr) << "overlapped lines pick neither";
}

TEST(SamplerRegionHandle, ADragByFlagOrLineIsOneUndoStep) {
    Scene scene;
    drag(scene.start(), 0.3, 4.0f, juce::ModifierKeys(kLeft.getRawFlags() | juce::ModifierKeys::commandModifier));
    EXPECT_NEAR(scene.value("start"), 0.3f, 0.005f);
    drag(scene.end(), 0.8, 36.0f, juce::ModifierKeys(kLeft.getRawFlags() | juce::ModifierKeys::commandModifier));
    EXPECT_NEAR(scene.value("end"), 0.8f, 0.005f);

    ASSERT_TRUE(scene.canvas.undo.undo());
    EXPECT_FLOAT_EQ(scene.value("end"), 1.0f);
    EXPECT_NEAR(scene.value("start"), 0.3f, 0.005f);
    ASSERT_TRUE(scene.canvas.undo.undo());
    EXPECT_FLOAT_EQ(scene.value("start"), 0.0f);
    EXPECT_FALSE(scene.canvas.undo.canUndo());
}

TEST(SamplerRegionHandle, ShiftSlowsADrag) {
    Scene scene;
    const juce::ModifierKeys shiftFree(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier |
                                       juce::ModifierKeys::shiftModifier);
    drag(scene.start(), 0.5, 30.0f, shiftFree);
    EXPECT_NEAR(scene.value("start"), 0.5f * 0.1f, 0.01f) << "a tenth of the pointer's travel";
}

TEST(SamplerRegionHandle, HandlesNeverCross) {
    Scene scene;
    scene.set("end", 0.6f);
    drag(scene.start(), 0.9, 30.0f);
    EXPECT_LE(scene.value("start"), scene.value("end"));
    EXPECT_NEAR(scene.value("start"), 0.6f, 0.01f);
    scene.set("start", 0.4f);
    drag(scene.end(), 0.1, 30.0f);
    EXPECT_GE(scene.value("end"), scene.value("start"));
    scene.set("end", 0.5f);
    scene.start().keyPressed(juce::KeyPress(juce::KeyPress::endKey));
    EXPECT_FLOAT_EQ(scene.value("start"), scene.value("end"));
}

TEST(SamplerRegionHandle, ADragSettlesOnAZeroCrossingAndCommandPlacesFreely) {
    Scene scene;
    const auto level = [&scene] {
        const auto sample = scene.sampler().getSample();
        return std::abs(sample->audio.getSample(0, juce::roundToInt(scene.value("start") * (kFrames - 1))));
    };
    drag(scene.start(), 0.3, 30.0f);
    EXPECT_LT(level(), 0.02f);
    drag(scene.start(), 0.5012, 30.0f, juce::ModifierKeys(kLeft.getRawFlags() | juce::ModifierKeys::commandModifier));
    EXPECT_NEAR(scene.value("start"),
                (scene.start().xFor(0.5012) - scene.start().xFor(0.0)) /
                    (float)(scene.start().getTrack().getWidth() - 1),
                1e-4f);
}

TEST(SamplerRegionHandle, EscDuringADragRestoresAndLeavesNoUndoStep) {
    Scene scene;
    auto& handle = scene.start();
    const juce::Point<float> from(handle.lineX(), (float)handle.getTrack().getY() + 30.0f);
    handle.mouseDown(at(handle, from, kLeft));
    handle.mouseDrag(at(handle, onTrack(handle, 0.6, 30.0f), kLeft));
    EXPECT_GT(scene.value("start"), 0.5f);
    EXPECT_TRUE(press(handle, juce::KeyPress::escapeKey));
    EXPECT_FLOAT_EQ(scene.value("start"), 0.0f);
    handle.mouseDrag(at(handle, onTrack(handle, 0.7, 30.0f), kLeft));
    handle.mouseUp(at(handle, onTrack(handle, 0.7, 30.0f), kLeft));
    EXPECT_FLOAT_EQ(scene.value("start"), 0.0f) << "the rest of the press does nothing";
    EXPECT_FALSE(scene.canvas.undo.canUndo());
}

TEST(SamplerRegionHandle, KeysStepJumpAndReset) {
    Scene scene;
    auto& start = scene.start();
    press(start, juce::KeyPress::rightKey);
    EXPECT_NEAR(scene.value("start"), 0.01f, 1e-5f);
    press(start, juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier);
    EXPECT_NEAR(scene.value("start"), 0.011f, 1e-5f);
    press(start, juce::KeyPress::pageUpKey);
    EXPECT_NEAR(scene.value("start"), 0.111f, 1e-5f);
    press(start, juce::KeyPress::endKey);
    EXPECT_FLOAT_EQ(scene.value("start"), 1.0f);
    press(start, juce::KeyPress::homeKey);
    EXPECT_FLOAT_EQ(scene.value("start"), 0.0f);
    press(start, juce::KeyPress::pageUpKey);
    press(start, juce::KeyPress::deleteKey);
    EXPECT_FLOAT_EQ(scene.value("start"), 0.0f);
    press(scene.end(), juce::KeyPress::pageDownKey);
    EXPECT_NEAR(scene.value("end"), 0.9f, 1e-5f);
    scene.end().mouseDoubleClick(at(scene.end(), {scene.end().lineX(), 130.0f}, kLeft));
    EXPECT_FLOAT_EQ(scene.value("end"), 1.0f);
    EXPECT_FALSE(press(start, juce::KeyPress::spaceKey)) << "Space stays the transport's";

    press(start, juce::KeyPress::returnKey);
    ASSERT_NE(start.getValueEditor(), nullptr);
    start.getValueEditor()->setText("40", juce::sendNotificationSync);
    EXPECT_NEAR(scene.value("start"), 0.4f, 1e-5f);
}

TEST(SamplerRegionHandle, ClosingTheTypedValueWithEscGivesTheKeysBackToTheHandle) {
    Scene scene;
    auto& top = scene.canvas.editor;
    top.setSize(800, 600);
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr || nativeWindowsAbortHere())
        GTEST_SKIP() << "needs a display and a native window for keyboard focus";
    top.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    top.setVisible(true);
    struct Off {
        juce::Component& c;
        ~Off() { c.removeFromDesktop(); }
    } offDesktop{top};

    auto& start = scene.start();
    press(start, juce::KeyPress::returnKey);
    auto* editor = start.getValueEditor();
    ASSERT_NE(editor, nullptr);
    auto* text = editor->getCurrentTextEditor();
    ASSERT_NE(text, nullptr);
    if (!text->hasKeyboardFocus(true))
        GTEST_SKIP() << "the window was not given keyboard focus here";
    text->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    ASSERT_TRUE(synth::test::waitUntil([&] { return start.getValueEditor() == nullptr; }));
    EXPECT_TRUE(start.hasKeyboardFocus(false));
    EXPECT_FLOAT_EQ(scene.value("start"), 0.0f);
}

TEST(SamplerRegionHandle, TabGoesLoadSampleStartEndMode) {
    Scene scene;
    scene.set("start", 0.9f); // the order does not follow where the handles are
    scene.set("end", 0.1f);
    const auto stops = scene.card().getKeyboardControls();
    const auto load = std::find(stops.begin(), stops.end(), &scene.chrome().getLoadSampleButton());
    ASSERT_NE(load, stops.end());
    ASSERT_GE(stops.end() - load, 4);
    EXPECT_EQ(*(load + 1), &scene.start());
    EXPECT_EQ(*(load + 2), &scene.end());
    EXPECT_EQ((*(load + 3))->getTitle(), "Mode");

    Scene empty(false);
    const auto none = empty.card().getKeyboardControls();
    EXPECT_EQ(std::find(none.begin(), none.end(), &empty.start()), none.end()) << "no sample, no stop";
}

TEST(SamplerRegionHandle, ARightClickOffersAutomate) {
    Scene scene;
    const auto menu = rightClickOnCard(scene.card(), scene.start());
    juce::PopupMenu::MenuItemIterator it(menu);
    bool automate = false;
    while (it.next())
        automate = automate || it.getItem().text.startsWith("Automate");
    EXPECT_TRUE(automate);
    EXPECT_FLOAT_EQ(scene.value("start"), 0.0f);
}

TEST(SamplerRegionHandle, TheCardIsNarrowerAndOneWidthInEveryMode) {
    Scene scene;
    const int width = scene.card().getWidth();
    EXPECT_EQ(width, 404);
    for (const float mode : {0.5f, 1.0f, 0.0f}) {
        findParameterByID(&scene.sampler(), "playMode")->setValueNotifyingHost(mode);
        scene.card().getCardBody()->flushPendingConditionUpdate();
        EXPECT_EQ(scene.card().getWidth(), width) << mode;
    }
}

TEST(SamplerRegionHandle, ALayoutSavedWithTheKnobsKeepsWorking) {
    const auto& defaults = synth::DefaultCardLayouts::builtIn();
    synth::CardSection section;
    section.id = "main";
    for (const char* id : {"start", "end", "level"}) {
        synth::CardParamItem item;
        item.paramId = id;
        section.items.emplace_back(item);
    }
    synth::CardLayout saved;
    saved.sections = {section};
    saved.basedOn = "Sampler@5";
    saved.widthStep = 2.0;

    const auto resolved = synth::resolveModuleCardLayout("Sampler", saved.toVar(), nullptr, defaults, nullptr);
    ASSERT_TRUE(resolved.layout.has_value());
    EXPECT_EQ(resolved.source, synth::ResolvedModuleCardLayout::Source::Instance);
    EXPECT_EQ(resolved.layout->widthStep, 1.5);
    EXPECT_EQ(resolved.layout->sections, saved.sections);

    SamplerModule module;
    const auto plan = synth::CardBodyPlan::forModule(module, resolved.layout);
    for (const auto& planned : plan.items)
        if (planned.param != nullptr && (planned.param->paramID == "start" || planned.param->paramID == "end"))
            EXPECT_LT(planned.section, 0) << "the handles edit it";
}

// The card nobody rearranged, as a project saved it against the revision 5 default: today's controls, and the width
// the project has. Only that revision's own 560 px step follows the card down to 420.
TEST(SamplerRegionHandle, AnUntouchedRevisionFiveCardTakesTodaysControlsAndKeepsItsWidth) {
    const auto fixture = juce::File(TESTS_ROOT_DIR).getChildFile("fixtures/sampler-revision5-card-layout.json");
    const auto saved = juce::JSON::parse(fixture.loadFileAsString());
    ASSERT_TRUE(saved.getDynamicObject() != nullptr) << fixture.getFullPathName();
    const auto& defaults = synth::DefaultCardLayouts::builtIn();
    const auto today = synth::resolveModuleCardLayout("Sampler", {}, nullptr, defaults, nullptr);
    ASSERT_TRUE(today.layout.has_value());

    const std::pair<std::optional<double>, std::optional<double>> widths[] = {
        {std::nullopt, std::nullopt}, {1.0, 1.0}, {1.5, 1.5}, {2.0, 1.5}, {2.5, 2.5}};
    for (const auto& [before, after] : widths) {
        const auto withWidth = saved.clone();
        if (before)
            withWidth.getDynamicObject()->setProperty("width", *before);
        const auto resolved = synth::resolveModuleCardLayout("Sampler", withWidth, nullptr, defaults, nullptr);
        ASSERT_TRUE(resolved.layout.has_value());
        EXPECT_EQ(resolved.source, synth::ResolvedModuleCardLayout::Source::Instance);
        EXPECT_EQ(resolved.layout->sections, today.layout->sections) << "the fixture is the revision 5 default";
        EXPECT_EQ(resolved.layout->widthStep, after) << "saved at " << before.value_or(0.0);
    }
}

TEST(SamplerRegionHandle, AMacroFaceStillShowsAStartKnob) {
    SamplerModule module;
    synth::CardParamItem item;
    item.node = "a";
    item.paramId = "start";
    synth::CardSection section;
    section.id = "main";
    section.items.emplace_back(item);
    synth::CardLayout face;
    face.sections = {section};
    const auto plan = synth::CardBodyPlan::forFace(face, [&module](const juce::String&, const juce::String& id) {
        synth::FaceParam out;
        out.module = &module;
        out.param = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&module, id));
        return out;
    });
    ASSERT_EQ(plan.items.size(), 1u);
    EXPECT_EQ(plan.items[0].param->paramID, "start");
}

TEST(SamplerRegionHandle, FadeInWhenASampleArrivesAndOnlyThen) {
    Scene scene(false);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    const juce::ScopeGuard restore{[] { synth::ui::FadeVisibility::setAnimateOffScreenForTest(false); }};
    const auto load = [&scene] {
        scene.sampler().installSample(
            sampler_test::makeSample(kFrames, 1, 44100.0, [](int, int i) { return 0.5f * std::sin((float)i * 0.03f); }),
            false);
        scene.chrome().poll();
    };

    load();
    EXPECT_TRUE(scene.start().isVisible());
    EXPECT_EQ(scene.start().getAlpha(), 0.0f) << "no pop: the first frame of the fade";
    EXPECT_EQ(scene.end().getAlpha(), 0.0f);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_EQ(scene.start().getAlpha(), 1.0f);

    load(); // another sample: the handles were already there
    EXPECT_EQ(scene.start().getAlpha(), 1.0f) << "a refresh that changes no visibility starts no fade";
    EXPECT_EQ(scene.end().getAlpha(), 1.0f);
}

TEST(SamplerRegionHandle, TheLineDragsWhereACableWouldLandWhileNothingIsCabled) {
    Scene scene;
    drag(scene.start(), 0.3, scene.start().landingPoint().y);
    EXPECT_NEAR(scene.value("start"), 0.3f, 0.01f) << "no cable, no dot: the line is the handle's";
    drag(scene.end(), 0.7, scene.end().landingPoint().y);
    EXPECT_NEAR(scene.value("end"), 0.7f, 0.01f);
}

namespace {

// An LFO cabled to the Sampler's Start, and where that cable is drawn.
struct StartCable {
    Scene& scene;
    explicit StartCable(Scene& s)
        : scene(s) {
        const auto lfo = scene.canvas.add(std::make_unique<LFOModule>(), 0, 500);
        scene.canvas.engine.addModRouting(lfo, 0, scene.id, SamplerModule::kPositionCVCh);
        scene.canvas.editor.updateComponents();
        scene.canvas.editor.timerCallback();
    }
    GraphEditor::VisibleCable cable() const {
        for (const auto& c : scene.canvas.editor.buildVisibleCables())
            if (c.destNodeId == scene.id.uid && c.destChannel == SamplerModule::kPositionCVCh)
                return c;
        ADD_FAILURE() << "no cable into Start";
        return {};
    }
    juce::Point<int> endOnCard() const { return (cable().p2 - scene.card().getPosition().toFloat()).roundToInt(); }
};

void setMode(Scene& scene, bool instrument) {
    findParameterByID(&scene.sampler(), "playMode")->setValueNotifyingHost(instrument ? 1.0f : 0.0f);
    scene.card().getCardBody()->flushPendingConditionUpdate();
    scene.canvas.editor.timerCallback();
}

// The parked dot sits on `control`, a press there goes to the card, and it picks the cable up.
void expectParkedAndPickable(Scene& scene, const StartCable& start, juce::Component& control) {
    ASSERT_TRUE(start.cable().parkedEnd);
    const auto dot = start.endOnCard();
    const auto area = scene.card().getLocalArea(&control, control.getLocalBounds());
    EXPECT_TRUE(area.contains(dot)) << dot.toString() << " outside " << area.toString();
    ASSERT_TRUE(scene.card().parkedDotChannelAt(dot).has_value());
    EXPECT_EQ(scene.card().getComponentAt(dot), &scene.card()) << "the press reaches the card";
    scene.card().mouseDown(makeModuleClickWithMods(scene.card(), dot, plainLeftClick()));
    scene.card().mouseDrag(makeModuleClickWithMods(scene.card(), dot + juce::Point<int>(0, 40), plainLeftClick()));
    EXPECT_TRUE(scene.canvas.editor.isCableDragFrom(scene.card()));
    scene.canvas.editor.cancelLiveDragGestures();
    auto* button = scene.card().getParkedDotButton(scene.card().parkedCableSlot(SamplerModule::kPositionCVCh));
    ASSERT_NE(button, nullptr) << "the dot has a focusable button that lists its modulations";
}

juce::Component& sampleSegment(Scene& scene) {
    auto* mode = dynamic_cast<synth::ui::CardSegmentedSwitch*>(scene.card().getCardBody()->findWidget("playMode"));
    return *mode->getSegment(SamplerModule::kModeSample);
}

} // namespace

TEST(SamplerRegionHandle, ACableOnStartParksOnTheSampleSegmentInInstrumentMode) {
    Scene scene;
    Scene bare;
    StartCable start(scene);
    const auto onHandle = start.cable().p2;
    EXPECT_FALSE(start.cable().parkedEnd);

    setMode(scene, true);
    setMode(bare, true);
    expectParkedAndPickable(scene, start, sampleSegment(scene));
    EXPECT_EQ(scene.card().getHeight(), bare.card().getHeight()) << "no jack row appears for it";

    EXPECT_EQ(scene.card().getParkedDotButton(scene.card().parkedCableSlot(SamplerModule::kPositionCVCh))->getTitle(),
              "Sample, 1 modulation");
    EXPECT_EQ(scene.card().revealParkedKnob(SamplerModule::kPositionCVCh), &sampleSegment(scene));
    EXPECT_EQ(findParameterByID(&scene.sampler(), "playMode")->getValue(), 1.0f) << "a heading never switches Mode";

    setMode(scene, false);
    EXPECT_FALSE(start.cable().parkedEnd);
    EXPECT_LT(start.cable().p2.getDistanceFrom(onHandle), 0.5f) << "back on the handle";
}

TEST(SamplerRegionHandle, ACableOnStartParksOnLoadSampleUntilASampleArrives) {
    Scene scene(false);
    StartCable start(scene);
    expectParkedAndPickable(scene, start, scene.chrome().getLoadSampleButton());

    scene.sampler().installSample(sampler_test::makeSample(kFrames, 1, 44100.0, [](int, int) { return 0.25f; }), false);
    scene.chrome().poll();
    scene.canvas.editor.timerCallback();
    EXPECT_FALSE(start.cable().parkedEnd);
    EXPECT_LT(start.cable().p2.getDistanceFrom(scene.card().getPosition().toFloat() +
                                               scene.start().getPosition().toFloat() + scene.start().landingPoint()),
              0.5f);
}

TEST(SamplerRegionHandle, TheStartCableGlidesToTheModeRow) {
    Scene scene;
    StartCable start(scene);
    const auto onHandle = start.cable().p2;

    FadeAnimateGuard guard;
    setMode(scene, true);
    auto& glide = graph_editor_paint::CanvasMemo::of(scene.canvas.editor)->cableEndGlide();
    ASSERT_TRUE(glide.isLive());
    EXPECT_LT(start.cable().p2.getDistanceFrom(onHandle), 0.5f) << "the first frame has not moved";
    glide.completeForTest();
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_GT(start.cable().p2.getDistanceFrom(onHandle), 20.0f);
}

namespace {

// The "No sound" warning on the card, found by the words it says; null until there has been one.
juce::Component* pastEndWarning(Scene& scene) {
    for (auto* child : scene.card().getChildren())
        if (child->getTitle() == "No sound: Start is past End")
            return child;
    return nullptr;
}

// The values modulation would move to, set directly (only modulation may cross the handles), and one ring frame.
void crossTo(Scene& scene, float end) {
    scene.set("end", end);
    scene.card().tickModulationRings();
}

} // namespace

TEST(SamplerRegionHandle, TheNoSoundWarningIsHeldSoAFastLfoNeverStrobesIt) {
    FadeAnimateGuard guard;
    Scene scene;
    scene.set("start", 0.5f);
    StartCable start(scene);
    crossTo(scene, 0.8f);
    EXPECT_EQ(pastEndWarning(scene), nullptr) << "nothing exists before the first crossing";

    crossTo(scene, 0.4f);
    auto* warning = pastEndWarning(scene);
    ASSERT_NE(warning, nullptr);
    EXPECT_TRUE(warning->isVisible());
    EXPECT_LT(warning->getAlpha(), 1.0f) << "it fades in";
    const int over = scene.card().getIndexOfChildComponent(warning);
    EXPECT_GT(over, scene.card().getIndexOfChildComponent(&scene.start())) << "no line runs through the words";
    EXPECT_GT(over, scene.card().getIndexOfChildComponent(&scene.end()));
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    auto* hold = dynamic_cast<juce::Timer*>(warning);
    ASSERT_NE(hold, nullptr);
    EXPECT_FALSE(hold->isTimerRunning());

    crossTo(scene, 0.8f);
    EXPECT_TRUE(warning->isVisible()) << "held after the crossing ends";
    EXPECT_EQ(warning->getAlpha(), 1.0f);
    ASSERT_TRUE(hold->isTimerRunning());
    EXPECT_EQ(hold->getTimerInterval(), 600);

    crossTo(scene, 0.4f);
    EXPECT_FALSE(hold->isTimerRunning()) << "crossed again: the hold starts over";
    crossTo(scene, 0.8f);
    hold->timerCallback(); // the 600 ms are up
    EXPECT_FALSE(hold->isTimerRunning());
    EXPECT_TRUE(warning->isVisible()) << "it fades out";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(warning->isVisible());
}

TEST(SamplerRegionHandle, UnderReduceMotionTheWarningDoesNotFadeButIsStillHeld) {
    FadeAnimateGuard guard(synth::ui::AnimationMode::reduced);
    Scene scene;
    scene.set("start", 0.5f);
    StartCable start(scene);
    crossTo(scene, 0.4f);
    auto* warning = pastEndWarning(scene);
    ASSERT_NE(warning, nullptr);
    EXPECT_EQ(warning->getAlpha(), 1.0f);
    crossTo(scene, 0.8f);
    EXPECT_TRUE(warning->isVisible());
    auto* hold = dynamic_cast<juce::Timer*>(warning);
    ASSERT_TRUE(hold != nullptr && hold->isTimerRunning());
    hold->timerCallback();
    EXPECT_FALSE(warning->isVisible()) << "gone at once";
}

TEST(SamplerRegionHandle, TwoCablesIntoStartAddUpForTheNoSoundWarning) {
    Scene scene;
    scene.set("start", 0.2f);
    scene.set("end", 0.7f);
    AudioEngine::ModulationDisplayInfo cable{};
    cable.destNodeID = scene.id;
    cable.destChannelIndex = SamplerModule::kPositionCVCh;
    cable.modSignalValue = 0.3f;

    // Either cable alone leaves Start at 50 %, short of End; together they put it at 80 %, past it.
    scene.card().syncPastEndNotice({cable});
    EXPECT_EQ(pastEndWarning(scene), nullptr);
    scene.card().syncPastEndNotice({cable, cable});
    ASSERT_NE(pastEndWarning(scene), nullptr);
    EXPECT_TRUE(pastEndWarning(scene)->isVisible());
}

TEST(SamplerRegionHandle, UncablingACrossedHandleEndsTheNoSoundWarning) {
    Scene scene;
    scene.set("start", 0.5f);
    StartCable start(scene);
    crossTo(scene, 0.4f);
    auto* warning = pastEndWarning(scene);
    ASSERT_NE(warning, nullptr);

    for (const auto& info : scene.canvas.engine.getModulationDisplayInfo())
        scene.canvas.engine.removeModRouting(info.attenuverterNodeID);
    scene.canvas.editor.updateComponents();
    scene.canvas.editor.timerCallback();
    scene.card().tickModulationRings();
    auto* hold = dynamic_cast<juce::Timer*>(warning);
    ASSERT_TRUE(hold != nullptr && hold->isTimerRunning()) << "no cable, so nothing is crossed any more";
    hold->timerCallback();
    EXPECT_FALSE(warning->isVisible());
}

namespace {

// Granular mode with the grains on the wave, as after a few frames of a sounding note.
void playAndStepGrains(Scene& scene, int frames) {
    auto& grains = scene.chrome().getGrainPicture();
    juce::AudioBuffer<float> buffer(SamplerModule::kNumChannels, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < frames; ++i) {
        for (int block = 0; block < 3; ++block) {
            buffer.clear(); // its channels are inputs too
            scene.sampler().processBlock(buffer, midi);
        }
        grains.frame(1.0 / 30.0);
    }
}

void showGrains(Scene& scene) {
    scene.sampler().prepareToPlay(44100.0, 512);
    auto* mode = findParameterByID(&scene.sampler(), "playMode");
    mode->setValueNotifyingHost(mode->convertTo0to1((float)SamplerModule::kModeGranular));
    scene.chrome().getGrainPicture().setAnimateOffscreenForTest(true);
    scene.chrome().poll();
    playAndStepGrains(scene, 1);
    scene.chrome().poll();
    playAndStepGrains(scene, 6);
}

juce::Image paintCardPicture(Scene& scene) {
    juce::Image target(juce::Image::ARGB, scene.card().getWidth(), scene.card().getHeight(), true,
                       juce::SoftwareImageType());
    juce::Graphics g(target);
    scene.card().getCachedComponentImage()->paint(g);
    return target;
}

} // namespace

TEST(SamplerRegionHandle, TheHandlesStillWinTheMouseAndStayOnTopOfTheGrains) {
    Scene scene;
    scene.set("start", 0.5f);
    const auto at = juce::Point<int>(juce::roundToInt(scene.start().lineX()), scene.start().getTrack().getY() + 30);
    // The line is a pixel or two wide at a fraction of a pixel: compare its brightest pixel with and without grains.
    const auto brightest = [at](const juce::Image& image) {
        int red = 0;
        for (int x = at.x - 1; x <= at.x + 1; ++x)
            red = std::max(red, (int)image.getPixelAt(x, at.y).getRed());
        return red;
    };
    const int before = brightest(paintCardPicture(scene));
    showGrains(scene);
    ASSERT_TRUE(scene.chrome().getGrainPicture().isShowingGrains());
    EXPECT_EQ(scene.card().getComponentAt(at), &scene.start());
    // Brighter is fine: the line's soft edge is drawn twice, and a grain can lie behind it.
    EXPECT_GE(brightest(paintCardPicture(scene)), before - 24) << "the line is over the grains, not dimmed";
}

TEST(SamplerRegionHandle, DraggingStartStillWorksWhileGrainsSound) {
    Scene scene;
    scene.set("spray", 0.0f); // grains land on Start itself
    showGrains(scene);
    ASSERT_TRUE(scene.chrome().getGrainPicture().isShowingGrains());
    drag(scene.start(), 0.5, 30.0f);
    EXPECT_NEAR(scene.value("start"), 0.5f, 0.02f);
    playAndStepGrains(scene, 12);
    const auto& lenses = scene.chrome().getGrainPicture().getModel().lenses();
    ASSERT_FALSE(lenses.empty());
    for (const auto& lens : lenses)
        EXPECT_GE(lens.from, 0.45f) << "grains now start at the dragged Start";
}
