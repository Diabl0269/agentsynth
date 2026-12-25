// SamplerRegionHandleTests.cpp
// The Sampler card's Start and End handles on the waveform: where they can be grabbed, the drag (with the
// zero-crossing settle and Command), undo and Esc, the keys, Tab order, the card's menu and width, and a layout saved
// while Start and End were knobs. Everything goes through the real card and the real mouse and key handlers.

#include "../../../Modules/Sampler/SamplerTestWavs.h"
#include "../CardBody/CardBodyTestHelpers.h"
#include "Modules/SamplerModule.h"
#include "UI/Graph/CardBody/CardBodyPlan.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardBody/ModuleCardLayoutResolver.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SampleRegionHandle.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerChrome.h"
#include "UI/Layout/FadeVisibility.h"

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
    EXPECT_EQ(width, 400);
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
