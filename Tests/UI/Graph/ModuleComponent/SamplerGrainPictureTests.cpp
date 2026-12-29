// SamplerGrainPictureTests.cpp
// The grains on the Sampler card: listening only while the wave is up and Granular, frames only while something
// sounds, and frames that leave the card's picture alone (the handles over the grains: SamplerRegionHandleTests).

#include "../../../Modules/Sampler/SamplerTestWavs.h"
#include "../../../UnderTsan.h"
#include "../CardBody/CardCanvas.h"
#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "Modules/Sampler/SamplerGrainFeed.h"
#include "Modules/SamplerModule.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/GrainPicture.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerChrome.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/ZoomFrozenCachedImage.h"
#include "UI/ModuleViews/SampleWaveformComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <gtest/gtest.h>
#include <iostream>

using namespace cardbody_test;
using synth::ui::GrainPicture;
using synth::ui::SamplerChrome;

namespace {

constexpr int kBlock = 512;
constexpr double kStep = 1.0 / 30.0;

struct Scene {
    CardCanvas canvas;
    NodeID id;

    Scene() {
        id = canvas.add(std::make_unique<SamplerModule>(), 0, 0);
        canvas.editor.updateComponents();
        sampler().prepareToPlay(44100.0, kBlock);
        sampler().installSample(
            sampler_test::makeSample(44100, 1, 44100.0, [](int, int i) { return std::sin((float)i * 0.0314f); }),
            false);
        chrome().poll();
    }
    SamplerModule& sampler() { return *dynamic_cast<SamplerModule*>(canvas.processor(id)); }
    ModuleComponent& card() { return *canvas.card(id); }
    SamplerChrome& chrome() { return *dynamic_cast<SamplerChrome*>(card().getInstrumentChrome()); }
    GrainPicture& grains() { return chrome().getGrainPicture(); }
    synth::ui::ZoomFrozenCachedImage& cache() {
        return *dynamic_cast<synth::ui::ZoomFrozenCachedImage*>(card().getCachedComponentImage());
    }
    void mode(int index) {
        auto* p = findParameterByID(&sampler(), "playMode");
        p->setValueNotifyingHost(p->convertTo0to1((float)index));
    }
    void granular() {
        mode(SamplerModule::kModeGranular);
        grains().setAnimateOffscreenForTest(true);
        chrome().poll();
    }
    void play(int blocks) {
        juce::AudioBuffer<float> buffer(SamplerModule::kNumChannels, kBlock);
        juce::MidiBuffer midi;
        for (int i = 0; i < blocks; ++i) {
            buffer.clear(); // its channels are inputs too: the last block's audio would read as Trigger and Pitch CV
            sampler().processBlock(buffer, midi);
        }
    }
    void sound() {
        play(8);
        chrome().poll();
        for (int i = 0; i < 6; ++i) {
            play(3);
            grains().frame(kStep);
        }
    }
    SampleWaveformComponent& wave() {
        for (auto* child : card().getChildren())
            if (auto* found = dynamic_cast<SampleWaveformComponent*>(child))
                return *found;
        return *static_cast<SampleWaveformComponent*>(nullptr); // never: the card always has one
    }
    juce::Image paintCache() {
        juce::Image target(juce::Image::ARGB, card().getWidth(), card().getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(target);
        cache().paint(g);
        return target;
    }
};

} // namespace

TEST(SamplerGrainPicture, DoesNotListenInSampleModeOrOffScreen) {
    Scene scene;
    scene.grains().setAnimateOffscreenForTest(true);
    scene.chrome().poll();
    EXPECT_FALSE(scene.grains().isListening()) << "Sample mode";
    scene.grains().setAnimateOffscreenForTest(false);
    scene.mode(SamplerModule::kModeGranular);
    scene.chrome().poll();
    EXPECT_FALSE(scene.grains().isListening()) << "a card that is not on screen";
    EXPECT_FALSE(scene.sampler().getGrainFeed()->isAttached());
}

TEST(SamplerGrainPicture, RunsNoFramesUntilSomethingSounds) {
    Scene scene;
    scene.granular();
    EXPECT_TRUE(scene.grains().isListening());
    EXPECT_FALSE(scene.grains().isRunning());
    EXPECT_FALSE(scene.grains().isShowingGrains());
    scene.sound();
    EXPECT_TRUE(scene.grains().isRunning());
    EXPECT_FALSE(scene.grains().getModel().lenses().empty());
}

TEST(SamplerGrainPicture, StopsOnceTheLastGrainHasFaded) {
    Scene scene;
    scene.granular();
    scene.sound();
    scene.sampler().setBypassed(true);
    for (int i = 0; i < 90 && scene.grains().isRunning(); ++i) {
        scene.play(3);
        scene.grains().frame(kStep);
    }
    EXPECT_FALSE(scene.grains().isRunning());
    EXPECT_FALSE(scene.grains().isShowingGrains());
    EXPECT_TRUE(scene.grains().getModel().isIdle());
    scene.chrome().poll();
    EXPECT_FALSE(scene.grains().isRunning()) << "silence wakes nothing";
}

TEST(SamplerGrainPicture, GoingOffScreenStopsAtOnceAndStopsListening) {
    Scene scene;
    scene.granular();
    scene.sound();
    scene.grains().setAnimateOffscreenForTest(false);
    scene.grains().frame(kStep);
    EXPECT_FALSE(scene.grains().isRunning());
    EXPECT_FALSE(scene.grains().isListening());
    EXPECT_FALSE(scene.sampler().getGrainFeed()->isAttached());
}

TEST(SamplerGrainPicture, LeavingGranularFadesTheGrainsThenStopsListening) {
    Scene scene;
    scene.granular();
    scene.sound();
    scene.mode(0);
    scene.grains().frame(kStep);
    EXPECT_TRUE(scene.grains().isShowingGrains()) << "fades rather than pops";
    for (int i = 0; i < 90 && scene.grains().isRunning(); ++i)
        scene.grains().frame(kStep);
    EXPECT_FALSE(scene.grains().isListening());
}

TEST(SamplerGrainPicture, AFrameLeavesTheCardsPictureAlone) {
    Scene scene;
    scene.granular();
    scene.sound();
    const auto first = scene.paintCache();
    const int rasters = scene.cache().getRasterCountForTest();
    const int repaints = scene.cache().getLiveRepaintCountForTest();
    for (int i = 0; i < 5; ++i) {
        scene.play(3);
        scene.grains().frame(kStep);
        scene.paintCache();
    }
    EXPECT_GE(scene.cache().getLiveRepaintCountForTest(), repaints + 5);
    EXPECT_EQ(scene.cache().getRasterCountForTest(), rasters);
}

TEST(SamplerGrainPicture, AFileDragFadesTheGrainsAndKeepsTheHandles) {
    Scene scene;
    scene.granular();
    scene.sound();
    scene.chrome().dragEntered({"a.wav", "b.wav"});
    scene.grains().frame(kStep);
    EXPECT_TRUE(scene.grains().isShowingGrains()) << "fades rather than pops";
    EXPECT_TRUE(scene.chrome().hasLivePicture()) << "what sits on the wave is still drawn";
    for (int i = 0; i < 90 && scene.grains().isRunning(); ++i) {
        scene.play(3);
        scene.grains().frame(kStep);
    }
    EXPECT_FALSE(scene.grains().isShowingGrains());
    scene.chrome().dragLeft();
    scene.chrome().poll();
    EXPECT_TRUE(scene.grains().isListening());
}

TEST(SamplerGrainPicture, AShortGrainIsAtLeastThreePixelsWide) {
    Scene scene;
    const juce::Rectangle<float> area(10.0f, 20.0f, 300.0f, 72.0f);
    synth::ui::GrainLens lens;
    lens.from = 0.5f;
    lens.to = 0.5001f;
    lens.semitones = 40.0f;
    const auto box = GrainPicture::lensBox(lens, area);
    EXPECT_FLOAT_EQ(box.getWidth(), 3.0f);
    EXPECT_GE(box.getY(), area.getY()) << "far from the pitch sits at the edge, inside the wave";
    EXPECT_LE(box.getBottom(), area.getBottom());
}

TEST(SamplerGrainPicture, AFrameRepaintsOnlyTheWave) {
    Scene scene;
    scene.granular();
    scene.sound();
    scene.play(3);
    scene.grains().frame(kStep);
    const auto& last = synth::ui::ZoomFrozenCachedImage::lastRepaint();
    EXPECT_EQ(last.card, &scene.card());
    EXPECT_EQ(last.area, scene.wave().getBounds());
}

TEST(SamplerGrainPicture, NeverListensInInstrumentModeOrWithoutASample) {
    Scene instrument;
    instrument.grains().setAnimateOffscreenForTest(true);
    instrument.mode(SamplerModule::kModeInstrument);
    instrument.play(4);
    instrument.chrome().poll();
    EXPECT_FALSE(instrument.grains().isListening());

    CardCanvas canvas;
    const auto id = canvas.add(std::make_unique<SamplerModule>(), 0, 0);
    canvas.editor.updateComponents();
    auto& sampler = *dynamic_cast<SamplerModule*>(canvas.processor(id));
    auto& chrome = *dynamic_cast<SamplerChrome*>(canvas.card(id)->getInstrumentChrome());
    chrome.getGrainPicture().setAnimateOffscreenForTest(true);
    auto* mode = findParameterByID(&sampler, "playMode");
    mode->setValueNotifyingHost(mode->convertTo0to1((float)SamplerModule::kModeGranular));
    chrome.poll();
    EXPECT_FALSE(chrome.getGrainPicture().isListening()) << "no sample";
    EXPECT_FALSE(chrome.getGrainPicture().isRunning());
}

TEST(SamplerGrainPicture, ThePlayheadStepsAsideOnlyWhileTheGrainsListen) {
    Scene scene;
    EXPECT_FALSE(scene.wave().isPlayheadHidden()) << "Sample mode keeps its playhead";
    scene.granular();
    EXPECT_TRUE(scene.wave().isPlayheadHidden());
    scene.grains().setAnimateOffscreenForTest(false);
    scene.chrome().poll();
    EXPECT_FALSE(scene.wave().isPlayheadHidden());
}

TEST(SamplerGrainPicture, ReduceMotionShowsGrainsAtOnceAtFullStrength) {
    synth::ui::setReducedMotionForTest(true);
    Scene scene;
    scene.granular();
    scene.play(8);
    scene.chrome().poll();
    for (int i = 0; i < 3; ++i) {
        scene.play(3);
        scene.grains().frame(kStep);
    }
    const auto& lenses = scene.grains().getModel().lenses();
    EXPECT_FALSE(lenses.empty());
    for (const auto& lens : lenses) {
        EXPECT_FLOAT_EQ(lens.grow, 1.0f);
        EXPECT_FLOAT_EQ(lens.alpha, 0.75f);
    }
    EXPECT_FLOAT_EQ(scene.grains().getModel().dim(), 1.0f);
    synth::ui::setReducedMotionForTest(std::nullopt);
}

TEST(SamplerGrainPicture, SideIsColourAndPitchIsHeight) {
    Scene scene;
    const auto& colours = synth::theme::themeOf(scene.wave()).colors;
    EXPECT_EQ(GrainPicture::sideColour(colours, 0.0f), colours.textPrimary);
    EXPECT_EQ(GrainPicture::sideColour(colours, -1.0f), colours.hueViolet);
    EXPECT_EQ(GrainPicture::sideColour(colours, 1.0f), colours.hueAmber);
    EXPECT_EQ(GrainPicture::sideColour(colours, -0.4f), colours.hueViolet) << "full colour well before hard left";
    EXPECT_EQ(GrainPicture::sideColour(colours, 0.4f), colours.hueAmber);
    const juce::Rectangle<float> area(0.0f, 0.0f, 300.0f, 72.0f);
    synth::ui::GrainLens low, mid, high;
    low.semitones = -7.0f;
    high.semitones = 7.0f;
    low.from = mid.from = high.from = 0.2f;
    low.to = mid.to = high.to = 0.4f;
    EXPECT_LT(GrainPicture::lensBox(high, area).getCentreY(), GrainPicture::lensBox(mid, area).getCentreY());
    EXPECT_GT(GrainPicture::lensBox(low, area).getCentreY(), GrainPicture::lensBox(mid, area).getCentreY());
    EXPECT_NEAR(GrainPicture::lensBox(mid, area).getWidth(), 0.2f * 299.0f, 0.01f) << "length is the share of file";
}

TEST(SamplerGrainPicture, AUnisonSetIsOneLensThatKnowsItsCopies) {
    Scene scene;
    const auto set = [&](const char* id, float value) {
        auto* p = findParameterByID(&scene.sampler(), id);
        p->setValueNotifyingHost(p->convertTo0to1(value));
    };
    set("unison", 3.0f);
    set("detune", 40.0f);
    set("width", 1.0f);
    scene.granular();
    scene.sound();
    const auto& lenses = scene.grains().getModel().lenses();
    ASSERT_FALSE(lenses.empty());
    for (const auto& lens : lenses) {
        EXPECT_EQ(lens.copies, 3);
        EXPECT_GT(lens.detune, 0.0f);
        EXPECT_GT(lens.spread, 0.0f);
    }

    // One hand-set lens, painted twice: only its copy count differs, so every changed pixel is a shadow.
    auto& drawn = const_cast<std::vector<synth::ui::GrainLens>&>(lenses);
    drawn.resize(1);
    auto& lens = drawn.front();
    lens.from = 0.3f;
    lens.to = 0.7f;
    lens.core = -1.0f;
    lens.semitones = lens.pan = 0.0f;
    lens.spread = lens.alpha = lens.grow = 1.0f;
    lens.row = 0;
    const auto paint = [&](int copies) {
        lens.copies = copies;
        juce::Image target(juce::Image::ARGB, scene.card().getWidth() * 2, scene.card().getHeight() * 2, true,
                           juce::SoftwareImageType());
        juce::Graphics g(target);
        g.addTransform(juce::AffineTransform::scale(2.0f));
        scene.grains().paint(g);
        return target;
    };
    const auto one = paint(1), three = paint(3);
    const auto box = GrainPicture::lensBox(lens, scene.wave().getBounds().toFloat());
    const int x = juce::roundToInt(box.getCentreX() * 2.0f);
    const int above = juce::roundToInt((box.getCentreY() - 4.0f) * 2.0f);
    const int below = juce::roundToInt((box.getCentreY() + 4.0f) * 2.0f);
    EXPECT_NE(three.getPixelAt(x, above), one.getPixelAt(x, above)) << "a shadow above the grain";
    EXPECT_NE(three.getPixelAt(x, below), one.getPixelAt(x, below)) << "and one below";
    EXPECT_NE(three.getPixelAt(x, above), three.getPixelAt(x, below)) << "each in its side's colour";

    lens.detune = 0.0f;
    const auto together = paint(3);
    lens.detune = 2.0f;
    const auto apart = paint(3);
    const int far = juce::roundToInt((box.getCentreY() - 7.5f) * 2.0f);
    EXPECT_EQ(together.getPixelAt(x, far), one.getPixelAt(x, far));
    EXPECT_NE(apart.getPixelAt(x, far), one.getPixelAt(x, far)) << "more detune puts the shadows further apart";
}

// The cost of one painted frame with the cap's 96 lenses, at the 2x scale of a Retina screen.
TEST(SamplerGrainPicture, PaintingNinetySixGrainsIsCheap) {
    Scene scene;
    scene.sampler().setMidiInputWired(true);
    findParameterByID(&scene.sampler(), "density")->setValueNotifyingHost(1.0f);
    findParameterByID(&scene.sampler(), "grainSize")->setValueNotifyingHost(1.0f);
    scene.granular();
    juce::AudioBuffer<float> buffer(SamplerModule::kNumChannels, kBlock);
    juce::MidiBuffer notes, none;
    for (const int note : {48, 52, 55, 60, 64, 67, 72, 76})
        notes.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
    buffer.clear();
    scene.sampler().processBlock(buffer, notes);
    scene.play(8);
    scene.chrome().poll();
    for (int i = 0; i < 30; ++i) {
        scene.play(3);
        scene.grains().frame(kStep);
    }
    ASSERT_EQ((int)scene.grains().getModel().lenses().size(), synth::ui::GrainPictureModel::kMaxDrawn);

    juce::Image target(juce::Image::ARGB, scene.card().getWidth() * 2, scene.card().getHeight() * 2, true,
                       juce::SoftwareImageType());
    constexpr int kPaints = 100;
    const double started = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < kPaints; ++i) {
        juce::Graphics g(target);
        g.addTransform(juce::AffineTransform::scale(2.0f));
        scene.grains().paint(g);
    }
    const double each = (juce::Time::getMillisecondCounterHiRes() - started) / kPaints;
    std::cout << "[grain paint] " << each << " ms per frame, 96 lenses, 2x software" << std::endl;
    if (!synth::test::kUnderTsan) // there it measures the sanitizer, not the paint
        EXPECT_LT(each, 1000.0 / 30.0) << "a frame has to fit its own interval";
}

TEST(SamplerGrainPicture, TheReadingDotStaysInsideTheLensAndVanishesAtTheTips) {
    for (int shape = 0; shape < 3; ++shape)
        for (const float width : {3.0f, 8.0f, 60.0f}) {
            const juce::Rectangle<float> box(10.0f, 20.0f, width, 4.4f);
            const auto outline = GrainPicture::lensOutline(shape, box);
            EXPECT_TRUE(GrainPicture::dotBox(shape, box, box.getX()).isEmpty());
            EXPECT_TRUE(GrainPicture::dotBox(shape, box, box.getRight()).isEmpty());
            for (int step = 1; step < 40; ++step) {
                const auto dot = GrainPicture::dotBox(shape, box, box.getX() + width * (float)step / 40.0f);
                if (dot.isEmpty())
                    continue;
                for (int i = 0; i < 16; ++i) {
                    const float angle = juce::MathConstants<float>::twoPi * (float)i / 16.0f;
                    const auto rim = dot.getCentre() +
                                     juce::Point<float>(std::cos(angle), std::sin(angle)) * (0.45f * dot.getWidth());
                    EXPECT_TRUE(outline.contains(rim.x, rim.y, 0.01f))
                        << "shape " << shape << " width " << width << " at step " << step << " point " << i;
                }
            }
            const float peak = shape == 2 ? 0.2f : 0.5f;
            EXPECT_GT(GrainPicture::dotBox(shape, box, box.getX() + width * peak).getWidth(),
                      0.9f); // still a dot in the 3 px lens
        }
}
