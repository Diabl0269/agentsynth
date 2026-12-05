// Play clip in the piano roll: the same control the drum machine has
// (Tests/UI/DrumMachine/DrumMachinePreviewTests.cpp).

#include "PianoRollTestHelpers.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Layout/ClipLoopPreview.h"

#include <limits>

namespace {

struct RollLoop {
    PianoRollFixture f;
    std::vector<std::pair<double, double>> starts;
    int stops = 0;
    double beat = std::numeric_limits<double>::quiet_NaN();
    bool canPlay = true;
    ClipId clipId;

    RollLoop() {
        const auto track = f.doc.addTrack(TrackKind::Midi, "Track 1");
        clipId = f.doc.addClip(track, 4.0, 8.0, "Clip");
        auto& loop = f.roll; // the hooks are the editor's own (ClipLoopHooks)
        loop.onStartClipPreview = [this](double start, double end) {
            starts.push_back({start, end});
            beat = start;
            return canPlay;
        };
        loop.onStopClipPreview = [this] { ++stops; };
        loop.clipPreviewBeat = [this] { return beat; };
        f.open(clipId);
    }
    juce::Button& button() { return f.roll.getClipLoop().button(); }
    bool playing() { return f.roll.getClipLoop().isPlaying(); }
    bool shiftSpace() {
        return f.roll.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys::shiftModifier, 0));
    }
};

} // namespace

TEST(PianoRollClipPreviewTest, ShiftSpaceLoopsTheOpenClipAndPressedAgainStopsIt) {
    RollLoop r;
    EXPECT_TRUE(r.shiftSpace());
    ASSERT_EQ(r.starts.size(), 1u);
    EXPECT_DOUBLE_EQ(r.starts[0].first, 4.0);
    EXPECT_DOUBLE_EQ(r.starts[0].second, 12.0);
    EXPECT_TRUE(r.playing());
    EXPECT_TRUE(r.shiftSpace());
    EXPECT_EQ(r.stops, 1);
    EXPECT_FALSE(r.playing());
}

TEST(PianoRollClipPreviewTest, TheButtonSitsInTheHeaderLitWhileLoopingAndNamesTheKey) {
    RollLoop r;
    auto& button = r.button();
    EXPECT_TRUE(button.isVisible());
    EXPECT_FALSE(button.getBounds().isEmpty());
    EXPECT_LE(button.getBottom(), PianoRollComponent::kToolbarHeight);
    EXPECT_TRUE(button.getWantsKeyboardFocus());
    EXPECT_EQ(button.getTitle(), "Play clip");
    EXPECT_TRUE(button.getTooltip().contains("Space"));
    button.onClick();
    EXPECT_TRUE(button.getToggleState());
    EXPECT_EQ(button.getTitle(), "Stop clip");
}

TEST(PianoRollClipPreviewTest, ClosingTheRollOrOpeningAnotherClipStopsTheLoop) {
    RollLoop r;
    r.shiftSpace();
    r.f.roll.openClip(r.clipId);
    EXPECT_FALSE(r.playing());
    r.shiftSpace();
    r.f.roll.closeRoll();
    EXPECT_FALSE(r.playing());
    EXPECT_EQ(r.stops, 2);
}

TEST(PianoRollClipPreviewTest, ThePlayheadFollowsTheLoopAndALoopThatEndedItselfUnlightsTheButton) {
    RollLoop r;
    r.shiftSpace();
    r.beat = 6.0;
    r.f.roll.setPlayheadBeat(0.0);
    EXPECT_DOUBLE_EQ(r.f.roll.getPlayheadBeat(), 6.0);
    r.beat = std::numeric_limits<double>::quiet_NaN();
    r.f.roll.setPlayheadBeat(0.0);
    EXPECT_FALSE(r.playing());
    EXPECT_FALSE(r.button().getToggleState());
}

TEST(PianoRollClipPreviewTest, ShiftSpaceFollowsARebindOfPlayClip) {
    RollLoop r;
    ShortcutManager shortcuts;
    r.f.roll.setShortcutManager(&shortcuts);
    shortcuts.setBinding("drumMachinePlayClip", juce::KeyPress('y'));
    EXPECT_FALSE(r.shiftSpace());
    EXPECT_TRUE(r.f.roll.keyPressed(juce::KeyPress('y')));
    EXPECT_TRUE(r.playing());
}

TEST(PianoRollClipPreviewTest, BothClipEditorsUseTheSameControlAndWords) {
    RollLoop r;
    synth::ui::DrumMachineComponent drum;
    EXPECT_EQ(drum.getClipLoop().button().getButtonText(), r.button().getButtonText());
    EXPECT_EQ(drum.getClipLoop().button().getTooltip(), r.button().getTooltip());
}
