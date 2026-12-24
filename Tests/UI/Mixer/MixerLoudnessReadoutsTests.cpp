// MixerLoudnessReadoutsTests.cpp (docs/mixer/loudness.md): the Master column's two loudness readouts -- where they sit
// at every size, that the numbers fit their fields in every theme, how they ease, and what a click does.
#include "../../TestAudioHelpers.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroSet.h"
#include "Mixer/MasterLoudness.h"
#include "Modules/MasterModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Mixer/MixerLoudnessReadouts.h"
#include "UI/Mixer/MixerMasterColumn.h"
#include "UI/Mixer/MixerSections/MixerSectionLayout.h"
#include "UI/Mixer/MixerValueField.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include <cmath>
#include <gtest/gtest.h>
#include <vector>

using synth::LoudnessMeter;
using synth::MasterLoudness;
using synth::ui::MixerLoudnessReadouts;
using synth::ui::MixerSectionLayout;
constexpr int kLast = MixerLoudnessReadouts::LastSeconds;
constexpr int kSong = MixerLoudnessReadouts::WholeSong;
constexpr float kTick = 0.1f;

namespace {

MasterLoudness::Reading readingOf(float momentary, float shortTerm, float integrated) {
    MasterLoudness::Reading reading;
    reading.momentary = momentary;
    reading.shortTerm = shortTerm;
    reading.integrated = integrated;
    return reading;
}

void click(juce::Component& component, bool altDown = false) {
    const auto centre = component.getLocalBounds().getCentre().toFloat();
    const auto mods =
        juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | (altDown ? juce::ModifierKeys::altModifier : 0));
    component.mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), centre, mods, 0.0f, 0.0f,
                                       0.0f, 0.0f, 0.0f, &component, &component, juce::Time::getCurrentTime(), centre,
                                       juce::Time::getCurrentTime(), 1, false));
}

struct FullMotion {
    FullMotion() { synth::ui::setReducedMotionForTest(false); }
    ~FullMotion() { synth::ui::setReducedMotionForTest(std::nullopt); }
};

// Two readouts at the size the Master column gives them.
struct Readouts {
    MixerLoudnessReadouts view;
    Readouts() { view.setSize(136, MixerSectionLayout::kPanHeight); }
    juce::String text(int cell) { return view.getFieldForTest(cell).getText(); }
};

struct MasterRig {
    synth::theme::AppLookAndFeel laf;
    AudioEngine engine;
    AppUndoManager undoManager;
    GraphEditor editor{engine, &undoManager};
    synth::MacroSet macros;
    synth::ui::MixerMasterColumn column;

    MasterRig() {
        auto& graph = engine.getGraph();
        graph.setPlayConfigDetails(0, 2, 44100.0, 512);
        auto master = graph.addNode(std::make_unique<MasterModule>());
        column.configure(graph, undoManager, macros, editor, engine);
        column.setLookAndFeel(&laf);
        column.setNodeId(master->nodeID);
        column.setSize(140, 600);
    }
    ~MasterRig() { column.setLookAndFeel(nullptr); }

    /** Two seconds of a counted tone on the engine's live loudness, as the audio thread would feed it. */
    void playTone() {
        std::vector<float> tone(96000);
        for (size_t i = 0; i < tone.size(); ++i)
            tone[i] = 0.2f * (float)std::sin(0.13 * (double)i);
        engine.getMasterLoudness().process(tone.data(), tone.data(), (int)tone.size(), 48000.0, true);
    }
};

} // namespace

TEST(MixerLoudnessReadoutsTest, StartSilentWithTheirUnit) {
    Readouts r;
    EXPECT_EQ(r.text(kLast), "-inf LUFS");
    EXPECT_EQ(r.text(kSong), "-inf LUFS");
}

TEST(MixerLoudnessReadoutsTest, ANumberFromSilenceLandsAndLaterOnesEaseWithoutOvershoot) {
    const FullMotion motion;
    Readouts r;
    r.view.update(readingOf(-20.0f, -20.0f, -22.0f), kTick);
    EXPECT_EQ(r.text(kLast), "-20.0 LUFS");
    EXPECT_EQ(r.text(kSong), "-22.0 LUFS");

    r.view.update(readingOf(-10.0f, -10.0f, -21.98f), kTick);
    const float first = r.text(kLast).getFloatValue();
    EXPECT_GT(first, -20.0f);
    EXPECT_LT(first, -10.0f) << "on its way, not there";
    float last = first;
    for (int i = 0; i < 12; ++i) {
        r.view.update(readingOf(-10.0f, -10.0f, -21.98f), kTick);
        const float now = r.text(kLast).getFloatValue();
        EXPECT_GE(now, last);
        EXPECT_LE(now, -10.0f);
        last = now;
    }
    EXPECT_EQ(r.text(kLast), "-10.0 LUFS");
}

TEST(MixerLoudnessReadoutsTest, SilenceLandsAtOnce) {
    const FullMotion motion;
    Readouts r;
    r.view.update(readingOf(-20.0f, -20.0f, -20.0f), kTick);
    r.view.update(MasterLoudness::Reading{}, kTick);
    EXPECT_EQ(r.text(kLast), "-inf LUFS");
    EXPECT_EQ(r.text(kSong), "-inf LUFS");
}

TEST(MixerLoudnessReadoutsTest, ReduceMotionShowsEveryNumberAtOnce) {
    const FullMotion restore;
    synth::ui::setReducedMotionForTest(true);
    Readouts r;
    r.view.update(readingOf(-20.0f, -20.0f, -20.0f), kTick);
    r.view.update(readingOf(-10.0f, -10.0f, -12.0f), kTick);
    EXPECT_EQ(r.text(kLast), "-10.0 LUFS");
    EXPECT_EQ(r.text(kSong), "-12.0 LUFS");
}

TEST(MixerLoudnessReadoutsTest, AClickOnTheWholeSongAsksForAResetAndOneOnTheOtherDoesNot) {
    Readouts r;
    int resets = 0, all = 0;
    r.view.onResetWholeSong = [&] { ++resets; };
    r.view.onResetAllRequested = [&] { ++all; };
    click(r.view.getCellForTest(kLast));
    EXPECT_EQ(resets, 0);
    click(r.view.getCellForTest(kSong));
    EXPECT_EQ(resets, 1);
    EXPECT_EQ(all, 0);
    click(r.view.getCellForTest(kSong), true);
    click(r.view.getCellForTest(kLast), true);
    EXPECT_EQ(resets, 1);
    EXPECT_EQ(all, 2) << "Option-click is every meter's, from either readout";
}

TEST(MixerLoudnessReadoutsTest, TheTooltipsExplainAndNameTheKeyAndStayPutWhileNumbersMove) {
    Readouts r;
    r.view.setResetShortcutText("Ctrl+U");
    const auto tipOf = [&](int cell) {
        return dynamic_cast<juce::TooltipClient&>(r.view.getCellForTest(cell)).getTooltip();
    };
    const auto song = tipOf(kSong);
    const auto last = tipOf(kLast);
    EXPECT_TRUE(song.contains("Ctrl+U"));
    EXPECT_TRUE(last.contains("3 seconds"));
    r.view.update(readingOf(-9.0f, -9.0f, -9.0f), kTick);
    EXPECT_EQ(tipOf(kSong), song);
    EXPECT_EQ(tipOf(kLast), last);
}

TEST(MixerLoudnessReadoutsTest, AScreenReaderHearsWhatEachNumberIsAndTheMomentaryOneToo) {
    Readouts r;
    r.view.update(readingOf(-8.0f, -9.0f, -11.0f), 0.0f);
    for (const int cell : {kLast, kSong}) {
        auto& field = r.view.getFieldForTest(cell);
        const auto handler = field.createAccessibilityHandler();
        ASSERT_NE(handler->getValueInterface(), nullptr);
        const auto value = handler->getValueInterface()->getCurrentValueAsString();
        EXPECT_TRUE(value.contains(cell == kLast ? "-9.0 LUFS" : "-11.0 LUFS")) << value;
        EXPECT_EQ(value.contains("-8.0 LUFS"), cell == kLast) << value;
        EXPECT_TRUE(field.isAccessible());
        EXPECT_TRUE(field.getTitle().containsIgnoreCase("loudness"));
        EXPECT_TRUE(r.view.describeCell(cell).contains("LUFS"));
    }
}

// The row is a strip's pan row, so nothing around it moves; at every size the readouts are whole or gone.
TEST(MixerLoudnessReadoutsTest, TheyFitTheirRowAtEverySizeInEveryThemeOrStepAside) {
    bool sawLabels = false, sawFieldsOnly = false, sawNone = false;
    for (const auto& theme : synth::theme::builtInThemes()) {
        MasterRig rig;
        rig.laf.applyTheme(theme);
        for (const int width : {140, 120, 200})
            for (int height = 90; height <= 600; height += 3) {
                rig.column.setSize(width, height);
                auto& view = rig.column.getLoudnessReadouts();
                const auto geometry = MixerSectionLayout{}.resolve(height);
                SCOPED_TRACE(theme.id + " " + juce::String(width) + "x" + juce::String(height));
                ASSERT_EQ(view.getY(), geometry.panTop);
                ASSERT_EQ(view.getHeight(), geometry.panHeight);
                const auto bounds = synth::ui::mixerLoudnessBounds(view.getLocalBounds());
                ASSERT_EQ(view.areShown(), !bounds.isEmpty());
                ASSERT_EQ(view.getCellForTest(kLast).isVisible(), view.areShown());
                if (!view.areShown()) {
                    sawNone = true;
                    continue;
                }
                (bounds.label[0].isEmpty() ? sawFieldsOnly : sawLabels) = true;
                ASSERT_FALSE(view.getCellBounds(kLast).intersects(view.getCellBounds(kSong)));
                view.update(readingOf(-69.8f, -69.8f, -69.8f), 0.0f);
                for (const int cell : {kLast, kSong}) {
                    ASSERT_TRUE(view.getLocalBounds().contains(view.getCellBounds(cell)));
                    auto& field = view.getFieldForTest(cell);
                    ASSERT_GE(field.getHeight(), MixerSectionLayout::kPanGroupMinHeight);
                    // The text rectangle is a whole line tall, so in the shortest field its empty top and bottom may
                    // reach the border; the digits are two thirds of it.
                    const auto text = field.getTextBoundsForTest();
                    const auto box = field.getFieldBounds().toFloat();
                    ASSERT_TRUE(box.reduced(1.0f).contains(
                        text.withSizeKeepingCentre(text.getWidth(), text.getHeight() * 0.7f)));
                    ASSERT_TRUE(field.getText().startsWith("-69.8"));
                    if (width >= 140) {
                        ASSERT_EQ(field.getText(), "-69.8 LUFS") << "the mixer's own width has room for the unit";
                    }
                }
            }
    }
    EXPECT_TRUE(sawLabels && sawFieldsOnly && sawNone);
}

TEST(MixerLoudnessReadoutsTest, TheLabelsFitTheirCellsAndPaintInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        MasterRig rig;
        rig.laf.applyTheme(theme);
        auto& view = rig.column.getLoudnessReadouts();
        const auto bounds = synth::ui::mixerLoudnessBounds(view.getLocalBounds());
        ASSERT_FALSE(bounds.label[0].isEmpty());
        for (const int cell : {kLast, kSong}) {
            auto& readout = view.getCellForTest(cell);
            juce::Image image(juce::Image::ARGB, readout.getWidth(), readout.getHeight(), true,
                              juce::SoftwareImageType());
            juce::Graphics g(image);
            readout.paint(g);
            juce::Rectangle<int> ink;
            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth(); ++x)
                    if (image.getPixelAt(x, y).getAlpha() > 0)
                        ink = ink.isEmpty() ? juce::Rectangle<int>(x, y, 1, 1) : ink.getUnion({x, y, 1, 1});
            SCOPED_TRACE(theme.id);
            ASSERT_FALSE(ink.isEmpty());
            EXPECT_GT(ink.getX(), 0) << "cut on the left";
            EXPECT_LT(ink.getRight(), image.getWidth()) << "cut on the right";
            EXPECT_LE(ink.getBottom(), view.getFieldForTest(cell).getY()) << "runs into its field";
        }
    }
}

TEST(MixerLoudnessReadoutsTest, TheColumnShowsTheEnginesNumberAndAResetClearsItForEveryView) {
    MasterRig rig;
    rig.playTone();
    rig.column.refreshMeter(0.1f);
    auto& view = rig.column.getLoudnessReadouts();
    const auto song = rig.engine.getMasterLoudness().read().integrated;
    ASSERT_TRUE(std::isfinite(song));
    EXPECT_EQ(view.getFieldForTest(kSong).getText(), synth::ui::loudnessText(song));

    click(view.getCellForTest(kSong));
    EXPECT_EQ(view.getFieldForTest(kSong).getText(), "-inf LUFS") << "at once, not at the next tick";
    EXPECT_NE(view.getFieldForTest(kLast).getText(), "-inf LUFS");
    EXPECT_FALSE(std::isfinite(rig.engine.getMasterLoudness().read().integrated));
}
