// TimelineTakesButtonTests.cpp: the Takes button in a track header (docs/timeline/take-comping.md#the-lanes) -- its
// icon and count on one centre line at the default and the smallest header height, the key that does what the button
// does, the tooltip that names it, no summary row under the track, and the lit state following the lanes.
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "../MidiRemote/MidiRemoteMockProvider.h"
#include "MainComponent/MainComponent.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/TakeComp.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackTakesButton.h"
#include <cmath>
#include <gtest/gtest.h>
#include <optional>

using synth::ui::TrackTakesButton;

namespace {
// The default toggle chord differs per platform (Ctrl+L on Mac, Ctrl+Alt+L elsewhere).
juce::KeyPress takeToggleKey() {
    const auto mods = ShortcutManager::hostDefaultsPlatform() == ShortcutManager::DefaultsPlatform::Mac
                          ? juce::ModifierKeys(juce::ModifierKeys::ctrlModifier)
                          : juce::ModifierKeys(juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier);
    return juce::KeyPress('l', mods, 0);
}

struct TakesRig {
    BottomDockActiveTabResetGuardMDT resetGuard;
    MainComponent mc{std::make_unique<MidiRemoteMockProvider>()};
    synth::ui::TimelinePanelComponent* panel = nullptr;
    synth::TrackId track;

    explicit TakesRig(int takes = 3) {
        mc.setSize(1400, 900);
        mc.newPatchForTest();
        mc.simulateAddAudioTrackClick();
        mc.simulateAddAudioTrackClick();
        panel = &mc.getTimelinePanel();
        panel->setSize(1400, 700);
        track = mc.getTimelineDoc().getTracks()[0].id;
        std::vector<synth::Take> list;
        for (int i = 0; i < takes; ++i)
            list.push_back({"Audio/take-" + juce::String(i + 1) + ".wav", 0.0, 0.0, 8.0, {}});
        if (takes > 0)
            EXPECT_TRUE(synth::addTakes(mc.getTimelineDoc(), track, list, {0.5}));
    }
    synth::ui::TimelineTrackHeaderComponent& header() { return *panel->getTrackHeaderAt(0); }
    TrackTakesButton& button() {
        auto* b = dynamic_cast<TrackTakesButton*>(header().findChildWithID("trackTakesButton"));
        EXPECT_NE(b, nullptr);
        return *b;
    }
    synth::ui::TimelineTakeLanes& lanes() { return panel->takeLanes(); }
};

// The rows of the button's picture that hold ink (alpha over a third) in columns [x0, x1): first and last, or nothing.
std::optional<std::pair<int, int>> inkRows(const juce::Image& image, int x0, int x1) {
    int first = -1;
    int last = -1;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = std::max(0, x0); x < std::min(image.getWidth(), x1); ++x)
            if (image.getPixelAt(x, y).getAlpha() > 85) {
                first = first < 0 ? y : first;
                last = y;
            }
    return first < 0 ? std::nullopt : std::make_optional(std::make_pair(first, last));
}

void expectIconAndCountAligned(TakesRig& r, int headerHeight) {
    auto& header = r.header();
    header.setSize(header.getWidth(), headerHeight);
    auto& button = r.button();
    ASSERT_TRUE(button.isVisible());
    juce::Image image(juce::Image::ARGB, button.getWidth(), button.getHeight(), true);
    {
        juce::Graphics g(image);
        button.paintEntireComponent(g, true);
    }
    const auto layout = button.currentLayout();
    const int split = (int)std::floor(layout.icon.getRight()) + 1;
    const auto icon = inkRows(image, 0, split);
    ASSERT_TRUE(icon.has_value()) << "the icon draws at header height " << headerHeight;
    const double iconCentre = (icon->first + icon->second + 1) * 0.5;
    EXPECT_NEAR(iconCentre, button.getHeight() * 0.5, 1.0) << "the icon is centred in the button";
    if (!layout.showsCount) {
        EXPECT_FALSE(inkRows(image, split, image.getWidth()).has_value()) << "no digits where there is no room";
        return;
    }
    const auto count = inkRows(image, split, image.getWidth());
    ASSERT_TRUE(count.has_value());
    EXPECT_NEAR((count->first + count->second + 1) * 0.5, iconCentre, 1.0)
        << "icon and count share a vertical centre at header height " << headerHeight;
    EXPECT_NEAR(layout.icon.getCentreY(), layout.count.getCentreY(), 0.01);
}

} // namespace

TEST(TimelineTakesButtonTests, TheIconAndTheCountShareAVerticalCentreAtTheDefaultAndTheSmallestHeader) {
    TakesRig r;
    const int defaultHeight = r.header().getHeight();
    ASSERT_GT(defaultHeight, 0);
    expectIconAndCountAligned(r, defaultHeight);
    EXPECT_TRUE(r.button().currentLayout().showsCount) << "the default header reads the number";
    expectIconAndCountAligned(r, (int)std::lround(defaultHeight * 0.5)); // the smallest: half height
}

TEST(TimelineTakesButtonTests, TheNumberIsDroppedWhereItCannotBeReadAndTheTooltipSaysIt) {
    EXPECT_FALSE(TrackTakesButton::layoutFor(30, TrackTakesButton::kMinHeightForCount - 1, 3).showsCount);
    EXPECT_TRUE(TrackTakesButton::layoutFor(30, TrackTakesButton::kMinHeightForCount, 3).showsCount);
    TrackTakesButton button;
    button.setBounds(0, 0, 14, TrackTakesButton::kMinHeightForCount - 1);
    button.setTakes(3, false, "Vocal", "Ctrl+L");
    EXPECT_TRUE(button.getTooltip().contains("3 takes")) << button.getTooltip();
    button.setSize(30, 20);
    EXPECT_FALSE(button.getTooltip().contains("3 takes")) << "shown on the button, not repeated";
}

TEST(TimelineTakesButtonTests, TheToggleShortcutDefaultsToControlLAndTheTooltipNamesIt) {
    ShortcutManager manager;
    manager.setDefaultsPlatform(ShortcutManager::DefaultsPlatform::Mac);
    manager.resetToDefaults();
    const auto binding = manager.getBinding("timelineToggleTakeLanes");
    EXPECT_EQ(binding.getKeyCode(), (int)'l');
    EXPECT_EQ(binding.getModifiers().getRawFlags(), juce::ModifierKeys::ctrlModifier);

    TakesRig r;
    const auto hint = shortcutHintFor(&manager, "timelineToggleTakeLanes", {});
    ASSERT_TRUE(hint.isNotEmpty());
    TrackTakesButton button;
    button.setTakes(3, false, "Vocal", hint);
    EXPECT_TRUE(button.getTooltip().startsWith("Show takes")) << button.getTooltip();
    EXPECT_TRUE(button.getTooltip().contains(hint)) << button.getTooltip();
    EXPECT_TRUE(button.getTitle().startsWith("Show takes")) << button.getTitle();
    EXPECT_TRUE(button.getTitle().contains("3 takes")) << button.getTitle();
    button.setTakes(3, true, "Vocal", hint);
    EXPECT_TRUE(button.getTooltip().startsWith("Hide takes")) << button.getTooltip();
}

TEST(TimelineTakesButtonTests, TheButtonAndTheKeyDoTheSameAndNoSummaryRowSitsUnderTheTrack) {
    TakesRig r;
    auto& lanes = r.lanes();
    const int below = r.panel->getTrackHeaderAt(1)->getY();
    EXPECT_EQ(below, r.header().getBottom()) << "no summary row: the next track starts at the track's bottom edge";
    ASSERT_TRUE(r.button().isVisible());
    auto* other = dynamic_cast<TrackTakesButton*>(r.panel->getTrackHeaderAt(1)->findChildWithID("trackTakesButton"));
    ASSERT_NE(other, nullptr);
    EXPECT_TRUE(other->isVisible()) << "every audio track has the button, takes or not";
    EXPECT_TRUE(other->getTitle().contains("0 takes")) << other->getTitle();
    EXPECT_TRUE(other->currentLayout().showsCount) << "it reads 0, so the empty lanes are easy to find";
    r.mc.getTimelineDoc().addTrack(synth::TrackKind::Midi, "Keys");
    ASSERT_EQ(r.panel->getTrackHeaderCount(), 3);
    const auto* onMidi = r.panel->getTrackHeaderAt(2)->findChildWithID("trackTakesButton");
    EXPECT_TRUE(onMidi == nullptr || !onMidi->isVisible()) << "only an audio track has takes";

    r.button().onClick();
    lanes.landMotionForTest();
    EXPECT_TRUE(lanes.isExpanded(r.track));
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), below + 4 * synth::ui::TimelineTakeLanes::kRowHeight);
    const synth::ClipRow first{r.track, r.mc.getTimelineDoc().getTrack(r.track)->takeLanes.at(0).id};
    ASSERT_NE(lanes.headerFor(first), nullptr);
    EXPECT_EQ(lanes.headerFor(first)->getY(), below);
    EXPECT_FLOAT_EQ(r.button().getLit(), 1.0f) << "lit while open";
    EXPECT_TRUE(r.button().getToggleState());

    r.panel->focusTrackRow(r.track);
    ASSERT_TRUE(r.panel->keyPressed(takeToggleKey()));
    lanes.landMotionForTest();
    EXPECT_FALSE(lanes.isExpanded(r.track)) << "the key closes what the button opened";
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), below);
    EXPECT_FLOAT_EQ(r.button().getLit(), 0.0f);

    ASSERT_TRUE(r.panel->keyPressed(takeToggleKey()));
    lanes.landMotionForTest();
    EXPECT_TRUE(lanes.isExpanded(r.track)) << "and opens it again, as the button does";
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), below + 4 * synth::ui::TimelineTakeLanes::kRowHeight);
}

TEST(TimelineTakesButtonTests, TheButtonIsATabStopThatSpaceAndEnterPress) {
    TakesRig r;
    auto& button = r.button();
    EXPECT_TRUE(button.getWantsKeyboardFocus());
    EXPECT_FALSE(button.getMouseClickGrabsKeyboardFocus());
    EXPECT_TRUE(button.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_TRUE(r.lanes().isExpanded(r.track));
    EXPECT_TRUE(button.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_FALSE(r.lanes().isExpanded(r.track));
}

TEST(TimelineTakesButtonTests, AfterAPressTheLaneKeysActOnThatTrack) {
    for (const size_t i : {size_t{0}, size_t{1}}) {
        TakesRig r(0);
        const auto& tracks = r.mc.getTimelineDoc().getTracks();
        ASSERT_GE(tracks.size(), 2u);
        auto* button =
            dynamic_cast<TrackTakesButton*>(r.panel->getTrackHeaderAt((int)i)->findChildWithID("trackTakesButton"));
        ASSERT_NE(button, nullptr);
        const auto before = tracks[i].takeLanes.size();
        button->onClick();
        EXPECT_TRUE(r.panel->keyPressed(
            juce::KeyPress('t', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0)));
        EXPECT_GT(tracks[i].takeLanes.size(), before) << "track " << i;
    }
}
