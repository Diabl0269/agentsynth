// The ruler's tempo flags and their editor: what is shown for each change, and what applying and removing write.

#include "Transport/TransportService.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"
#include "UI/Timeline/TempoChangeEditor.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include "UI/Timeline/TransportReadout.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <gtest/gtest.h>

using synth::TransportService;
using synth::ui::TempoChangeEditor;

namespace {
struct Rig {
    TransportService transport;
    synth::ui::TimelineViewState view;
    synth::ui::TimelineRulerComponent ruler{view};

    Rig() {
        transport.prepare(48000.0, 512);
        view.pixelsPerBeat = 24.0;
        ruler.setSize(1600, 30);
        ruler.setTransport(&transport);
    }
};
} // namespace

TEST(TimelineRulerTempoTest, ApplyingAChangeShowsItsFlagAtTheBarAndRemovingTakesItAway) {
    Rig rig;
    EXPECT_TRUE(rig.ruler.buildTempoChips().empty());

    TempoChangeEditor editor(rig.transport, 8);
    editor.tempoFieldForTest().setText("90", false);
    editor.signatureFieldForTest().setText("3/4", false);
    ASSERT_TRUE(editor.apply());
    rig.ruler.syncTempoChips();

    const auto chips = rig.ruler.buildTempoChips();
    ASSERT_EQ(chips.size(), 1u);
    EXPECT_EQ(chips[0].position, synth::TempoPosition(8));
    EXPECT_EQ(chips[0].text, "90 bpm  3/4");
    EXPECT_GT(chips[0].bounds.getX(), (float)rig.view.beatToX(32.0));
    EXPECT_LE(chips[0].bounds.getBottom(), synth::ui::rulerLabelRowHeight(30)) << "clear of the marker band";
    EXPECT_EQ(rig.ruler.tempoChipAt(chips[0].bounds.getCentre()), synth::TempoPosition(8));

    rig.ruler.removeTempoChange(8);
    EXPECT_TRUE(rig.ruler.buildTempoChips().empty());
    EXPECT_EQ(rig.transport.getDocumentState().changes.count, 0);
}

TEST(TimelineRulerTempoTest, BarOneSetsTheSongsOwnTempoAndBadTextChangesNothing) {
    Rig rig;
    TempoChangeEditor first(rig.transport, 0);
    EXPECT_EQ(first.tempoFieldForTest().getText(), "120");
    first.tempoFieldForTest().setText("100", false);
    ASSERT_TRUE(first.apply());
    EXPECT_DOUBLE_EQ(rig.transport.getDocumentState().bpm, 100.0);

    TempoChangeEditor second(rig.transport, 4);
    second.tempoFieldForTest().setText("5000", false);
    EXPECT_FALSE(second.apply());
    second.tempoFieldForTest().setText("", false);
    second.signatureFieldForTest().setText("3/7", false);
    EXPECT_FALSE(second.apply());
    EXPECT_FALSE(second.errorTextForTest().isEmpty());
    EXPECT_EQ(rig.transport.getDocumentState().changes.count, 0);
}

TEST(TimelineRulerTempoTest, TheRampSwitchMakesTheChangeGlideInAndNeedsATempo) {
    Rig rig;
    TempoChangeEditor editor(rig.transport, 4);
    EXPECT_FALSE(editor.rampToggleForTest().getToggleState());
    editor.tempoFieldForTest().setText("60", false);
    editor.rampToggleForTest().setToggleState(true, juce::dontSendNotification);
    ASSERT_TRUE(editor.apply());
    const auto* change = rig.transport.getDocumentState().changes.atBar(4);
    ASSERT_NE(change, nullptr);
    EXPECT_TRUE(change->ramp);
    EXPECT_NEAR(rig.transport.getTempoMap().bpmAtBeat(8.0), 90.0, 1e-9);

    TempoChangeEditor reopened(rig.transport, 4);
    EXPECT_TRUE(reopened.rampToggleForTest().getToggleState());
    TempoChangeEditor meterOnly(rig.transport, 6);
    meterOnly.signatureFieldForTest().setText("3/4", false);
    meterOnly.rampToggleForTest().setToggleState(true, juce::dontSendNotification);
    EXPECT_FALSE(meterOnly.apply());
    EXPECT_EQ(rig.transport.getDocumentState().changes.count, 1);

    TempoChangeEditor first(rig.transport, 0);
    EXPECT_FALSE(first.rampToggleForTest().isEnabled());
}

namespace {
float contrast(juce::Colour a, juce::Colour b) {
    return (float)std::max({std::abs(a.getRed() - b.getRed()), std::abs(a.getGreen() - b.getGreen()),
                            std::abs(a.getBlue() - b.getBlue())}) /
           255.0f;
}
} // namespace

// Regression test for FRO2871: a ramp's flag on the ruler looked the same as a jump's.
TEST(TimelineRulerTempoTest, ARampsFlagCarriesItsSlopeAndAJumpsDoesNotInEveryTheme) {
    const synth::theme::ThemeManager themes;
    for (const auto& theme : themes.getThemes()) {
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        Rig rig;
        rig.ruler.setLookAndFeel(&lookAndFeel);
        synth::TempoChangeList changes;
        synth::TempoChange down{4, 60.0, 0, 0};
        down.ramp = true;
        synth::TempoChange up{12, 160.0, 0, 0};
        up.ramp = true;
        changes.put(down);
        changes.put({8, 100.0, 0, 0});
        changes.put(up);
        ASSERT_TRUE(rig.transport.setTempoChanges(changes));
        rig.ruler.syncTempoChips();
        rig.ruler.stepTempoChipFadesForTest(1000.0);
        const auto chips = rig.ruler.buildTempoChips();
        ASSERT_EQ(chips.size(), 3u) << theme.name;
        EXPECT_EQ(chips[0].slope, -1);
        EXPECT_EQ(chips[1].slope, 0);
        EXPECT_EQ(chips[2].slope, 1);
        EXPECT_GT(chips[0].bounds.getWidth(), chips[1].bounds.getWidth()) << "room for the glyph beside the same text";

        juce::Image image(juce::Image::ARGB, rig.ruler.getWidth(), rig.ruler.getHeight(), true,
                          juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            rig.ruler.paintEntireComponent(g, true);
        }
        // Inside the glyph's box (3 px in from the flag's edges): its upper-left and lower-left corners.
        const auto corners = [&](const synth::ui::TimelineRulerComponent::TempoChip& chip) {
            const int x = (int)std::ceil(chip.bounds.getX() + 4.0f);
            const int top = (int)std::ceil(chip.bounds.getY() + 3.0f);
            const int bottom = (int)std::floor(chip.bounds.getBottom() - 4.0f);
            return std::pair{image.getPixelAt(x, top), image.getPixelAt(x, bottom)};
        };
        const auto [downTop, downBottom] = corners(chips[0]);
        EXPECT_GT(contrast(downTop, downBottom), 0.15f) << theme.name << ": slowing down, the glyph starts high";
        const auto [upTop, upBottom] = corners(chips[2]);
        EXPECT_GT(contrast(upBottom, upTop), 0.15f) << theme.name << ": speeding up, the glyph starts low";
        EXPECT_LT(contrast(upTop, downBottom), 0.06f) << theme.name << ": the empty corners are the flag's wash";
        const auto [jumpTop, jumpBottom] = corners(chips[1]);
        EXPECT_LT(contrast(jumpTop, downBottom), 0.06f) << theme.name << ": a jump's flag has no glyph";
        EXPECT_LT(contrast(jumpBottom, downBottom), 0.06f) << theme.name;
        rig.ruler.setLookAndFeel(nullptr);
    }
}

namespace {
juce::Image paintRuler(synth::ui::TimelineRulerComponent& ruler) {
    juce::Image image(juce::Image::ARGB, ruler.getWidth(), ruler.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    ruler.paintEntireComponent(g, false);
    return image;
}

bool samePixels(const juce::Image& a, const juce::Image& b) {
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                return false;
    return true;
}
} // namespace

// The clock times beside the bar numbers: drawn only when asked for, and redrawn when the tempo moves them.
TEST(TimelineRulerTempoTest, ClockTimesAreDrawnWhenShownAndFollowTheTempo) {
    Rig rig;
    const auto barsOnly = paintRuler(rig.ruler);
    rig.ruler.setTimeDisplayMode(synth::ui::TimeDisplayMode::Both);
    EXPECT_FLOAT_EQ(rig.ruler.getUnitMix().beside, 1.0f) << "off screen it lands at once";
    rig.ruler.refreshClockLabels();
    const auto at120 = paintRuler(rig.ruler);
    EXPECT_FALSE(samePixels(barsOnly, at120));
    ASSERT_TRUE(rig.transport.setBpm(61.0));
    EXPECT_FALSE(samePixels(at120, paintRuler(rig.ruler)));
    rig.ruler.setTimeDisplayMode(synth::ui::TimeDisplayMode::Bars);
    EXPECT_TRUE(samePixels(barsOnly, paintRuler(rig.ruler)));
}

TEST(TimelineRulerTempoTest, AClockTimeGivesWayToATempoFlag) {
    Rig rig;
    synth::TempoChangeList changes;
    synth::TempoChange change;
    change.bar = 2;
    change.bpm = 60.0;
    ASSERT_TRUE(changes.put(change));
    ASSERT_TRUE(rig.transport.setTempoChanges(changes));
    rig.ruler.syncTempoChips();
    const auto chips = rig.ruler.buildTempoChips();
    ASSERT_EQ(chips.size(), 1u);
    const auto flag = chips.front().bounds.getSmallestIntegerContainer();
    const auto barsOnly = paintRuler(rig.ruler).getClippedImage(flag);
    rig.ruler.setTimeDisplayMode(synth::ui::TimeDisplayMode::Both);
    EXPECT_TRUE(samePixels(barsOnly, paintRuler(rig.ruler).getClippedImage(flag)));
}
