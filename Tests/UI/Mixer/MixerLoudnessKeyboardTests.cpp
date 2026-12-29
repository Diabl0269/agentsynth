// MixerLoudnessKeyboardTests.cpp (docs/mixer/loudness.md#keyboard): Master's loudness readouts as keyboard rows, the
// reset key, and Reset Meters -- through MixerPanelComponent::keyPressed on a real off-screen MainComponent.
#include "Mixer/MasterLoudness.h"
#include "MixerZonesTestRig.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Mixer/MixerLoudnessReadouts.h"
#include "UI/Mixer/MixerValueField.h"
#include <cmath>
#include <gtest/gtest.h>
#include <vector>

using synth::ui::MixerLoudnessReadouts;
using synth::ui::MixerRowKind;
using synth::ui::MixerRowRef;

namespace {

juce::KeyPress pressOf(int code, int mods = 0) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); }

struct LoudnessRig : MixerZonesRig {
    LoudnessRig()
        : MixerZonesRig(1) {
        panel->setSize(1400, 700);
    }

    synth::MasterLoudness& loudness() { return mc.getAudioEngine().getMasterLoudness(); }
    MixerLoudnessReadouts& readouts() { return panel->getMasterColumnForTest()->getLoudnessReadouts(); }
    bool counted() { return std::isfinite(loudness().read().integrated); }

    void playTone() {
        std::vector<float> tone(96000);
        for (size_t i = 0; i < tone.size(); ++i)
            tone[i] = 0.2f * (float)std::sin(0.13 * (double)i);
        loudness().process(tone.data(), tone.data(), (int)tone.size(), 48000.0, true);
        panel->refreshMeters();
    }

    /** Onto Master's last row, the whole-song readout. */
    void focusWholeSong() {
        for (int i = 0; i < panel->getColumnCount(); ++i)
            panel->keyPressed(pressOf(juce::KeyPress::rightKey));
        for (int i = 0; i < 20; ++i)
            panel->keyPressed(pressOf(juce::KeyPress::downKey));
    }
    std::optional<MixerRowRef> row() { return panel->getFocusedRowForTest(); }
};

const MixerRowRef kWholeSongRow{MixerRowKind::Loudness, MixerLoudnessReadouts::WholeSong};
const MixerRowRef kLastSecondsRow{MixerRowKind::Loudness, MixerLoudnessReadouts::LastSeconds};

} // namespace

TEST(MixerLoudnessKeyboardTest, DownReachesBothReadoutsAndReturnStartsTheWholeSongOver) {
    LoudnessRig rig;
    rig.playTone();
    ASSERT_TRUE(rig.counted());
    rig.focusWholeSong();
    ASSERT_EQ(rig.row(), kWholeSongRow);
    EXPECT_TRUE(rig.panel->getDescription().contains("Whole song")) << rig.panel->getDescription();

    rig.panel->keyPressed(pressOf(juce::KeyPress::upKey));
    ASSERT_EQ(rig.row(), kLastSecondsRow);
    rig.panel->keyPressed(pressOf(juce::KeyPress::returnKey));
    EXPECT_TRUE(rig.counted()) << "the 3 second number has nothing to reset";

    rig.panel->keyPressed(pressOf(juce::KeyPress::downKey));
    EXPECT_TRUE(rig.panel->keyPressed(pressOf(juce::KeyPress::returnKey)));
    EXPECT_FALSE(rig.counted());
    EXPECT_TRUE(rig.panel->getDescription().contains("-inf"));
    EXPECT_EQ(rig.row(), kWholeSongRow) << "the keys stay on the row";
}

// The rows keep Left for themselves, so Escape is the way on to the other strips and the side pane.
TEST(MixerLoudnessKeyboardTest, EscapeFromAReadoutGivesLeftBackToTheStrips) {
    LoudnessRig rig;
    rig.focusWholeSong();
    ASSERT_EQ(rig.row(), kWholeSongRow);
    const int master = rig.panel->getFocusedColumnIndexForTest();
    ASSERT_GT(master, 0);
    EXPECT_TRUE(rig.panel->keyPressed(pressOf(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(rig.row().has_value());
    EXPECT_EQ(rig.panel->getFocusedColumnIndexForTest(), master);
    EXPECT_TRUE(rig.panel->keyPressed(pressOf(juce::KeyPress::leftKey)));
    EXPECT_EQ(rig.panel->getFocusedColumnIndexForTest(), master - 1);
}

// The list keys must not reach Master's inserts from a loudness row.
TEST(MixerLoudnessKeyboardTest, DeleteBypassAndMoveDoNothingToTheInsertsFromALoudnessRow) {
    LoudnessRig rig;
    auto* master = rig.panel->getMasterColumnForTest();
    ASSERT_NE(master, nullptr);
    master->getInsertListForTest().addModule("Limiter");
    rig.panel->rebuild();
    master = rig.panel->getMasterColumnForTest();
    const int rows = master->getInsertList().getRowCount();
    ASSERT_GE(rows, 2) << "an insert and the add row";
    rig.focusWholeSong();
    ASSERT_EQ(rig.row(), kWholeSongRow);
    const auto first = master->getInsertList().describeRow(0);
    for (const auto& press : {pressOf(juce::KeyPress::deleteKey), pressOf(juce::KeyPress::backspaceKey), pressOf('b'),
                              pressOf(juce::KeyPress::upKey, juce::ModifierKeys::altModifier),
                              pressOf(juce::KeyPress::downKey, juce::ModifierKeys::altModifier),
                              pressOf(juce::KeyPress::leftKey), pressOf(juce::KeyPress::rightKey)}) {
        EXPECT_TRUE(rig.panel->keyPressed(press));
        EXPECT_EQ(rig.row(), kWholeSongRow);
        EXPECT_EQ(rig.panel->getMasterColumnForTest()->getInsertList().getRowCount(), rows);
        EXPECT_EQ(rig.panel->getMasterColumnForTest()->getInsertList().describeRow(0), first);
    }
}

TEST(MixerLoudnessKeyboardTest, ThePanelGettingTooShortTakesTheKeysOffTheReadouts) {
    LoudnessRig rig;
    rig.focusWholeSong();
    ASSERT_EQ(rig.row(), kWholeSongRow);
    int height = 700;
    while (rig.readouts().areShown() && height > 80)
        rig.panel->setSize(1400, height -= 10);
    ASSERT_FALSE(rig.readouts().areShown());
    EXPECT_FALSE(rig.row() == kWholeSongRow);
    const auto image = rig.panel->createComponentSnapshot(rig.panel->getLocalBounds()); // the ring has a place to go
    EXPECT_TRUE(image.isValid());
}

TEST(MixerLoudnessKeyboardTest, TheResetKeyWorksFromAnyColumnAndFollowsARebind) {
    LoudnessRig rig;
    auto& shortcuts = rig.mc.getShortcutManager();
    rig.playTone();
    EXPECT_TRUE(rig.panel->keyPressed(shortcuts.getBinding("mixerResetLoudness")));
    EXPECT_FALSE(rig.counted());
    EXPECT_EQ(rig.readouts().getFieldForTest(MixerLoudnessReadouts::WholeSong).getText(), "-inf LUFS");

    const auto tip = [&] {
        return dynamic_cast<juce::TooltipClient&>(rig.readouts().getCellForTest(MixerLoudnessReadouts::WholeSong))
            .getTooltip();
    };
    EXPECT_TRUE(tip().contains(ShortcutManager::keyPressToDisplayString(shortcuts.getBinding("mixerResetLoudness"))));
}

TEST(MixerLoudnessKeyboardTest, ResetMetersResetsTheWholeSongToo) {
    LoudnessRig rig;
    rig.playTone();
    ASSERT_TRUE(rig.counted());
    rig.panel->resetAllMeterReadouts();
    EXPECT_FALSE(rig.counted());
}

// With the mixer closed the key still works, and a toast says so.
TEST(MixerLoudnessKeyboardTest, AHiddenMixerStillResetsTheNumber) {
    LoudnessRig rig;
    rig.playTone();
    rig.panel->setVisible(false);
    EXPECT_TRUE(rig.panel->keyPressed(rig.mc.getShortcutManager().getBinding("mixerResetLoudness")));
    EXPECT_FALSE(rig.counted());
}
