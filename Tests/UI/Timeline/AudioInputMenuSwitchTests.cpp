// AudioInputMenuSwitchTests.cpp: which rows of the track Input menu get an on/off switch, what each switch reads and
// flips, and that a turned-off input can never be picked.
#include "UI/Layout/MenuSwitchRow.h"
#include "UI/Timeline/TimelineRoutingPane/AudioInputMenu.h"
#include <gtest/gtest.h>

namespace {
using synth::ui::AudioInputMenuIds;
using synth::ui::MenuSwitchRow;

synth::AudioInputStatus scarlett(std::uint32_t mask, int inputs = 4) {
    synth::AudioInputStatus status;
    status.deviceName = "Scarlett 4i4";
    status.deviceInputs = inputs;
    status.activeMask = mask;
    for (int c = 0; c < inputs; ++c)
        status.activeInputs += status.isChannelActive(c) ? 1 : 0;
    return status;
}

struct Menu {
    synth::AudioInputStatus now;
    std::vector<std::pair<int, int>> flips; // first jack, +count when on / -count when off
    synth::ui::AudioInputSwitches switches;
    juce::PopupMenu menu;

    explicit Menu(synth::AudioInputStatus status, const synth::AudioInputChoice& choice = {})
        : now(std::move(status)) {
        switches.status = [this] { return now; };
        switches.set = [this](int first, int count, bool used) { flips.push_back({first, used ? count : -count}); };
        menu = synth::ui::buildAudioInputMenu(choice, now, {}, &switches);
    }

    MenuSwitchRow* row(int id) {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            if (it.getItem().itemID == id)
                return dynamic_cast<MenuSwitchRow*>(it.getItem().customComponent.get());
        return nullptr;
    }
    bool hasItem(int id) {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            if (it.getItem().itemID == id)
                return true;
        return false;
    }
    // The same input list as a MIDI track's Voice in menu.
    void showVoiceMenu(const synth::AudioInputChoice& choice = {}) {
        menu = synth::ui::buildVoiceInputMenu(choice, now, &switches);
    }
};

constexpr int kMono = AudioInputMenuIds::kFirstMono;
constexpr int kStereo = AudioInputMenuIds::kFirstStereo;

synth::AudioInputChoice input(int first, int count) {
    synth::AudioInputChoice choice;
    choice.kind = synth::AudioInputChoice::Kind::Device;
    choice.firstChannel = first;
    choice.numChannels = count;
    choice.deviceName = "Scarlett 4i4";
    return choice;
}
} // namespace

TEST(AudioInputMenuSwitch, APairWithOneJackOffIsOffAndItsOnJackIsNot) {
    Menu m(scarlett(0b0111));
    ASSERT_NE(m.row(kStereo + 2), nullptr);
    EXPECT_FALSE(m.row(kStereo + 2)->getState().on);
    EXPECT_FALSE(m.row(kStereo + 2)->getState().pickable);
    EXPECT_TRUE(m.row(kMono + 2)->getState().on);
    EXPECT_FALSE(m.row(kMono + 3)->getState().on);
    EXPECT_EQ(m.row(kMono + 3)->getRowName(), "In 4") << "the switch says it is off, the name does not change";

    m.row(kStereo + 2)->flipSwitch();
    ASSERT_EQ(m.flips.size(), 1u);
    EXPECT_EQ(m.flips[0], (std::pair<int, int>{2, 2})) << "a stereo switch turns both jacks on";
}

TEST(AudioInputMenuSwitch, AMonoFlipShowsOnItsStereoRowAtTheNextRead) {
    Menu m(scarlett(0b1111));
    EXPECT_TRUE(m.row(kStereo)->getState().on);
    m.now = scarlett(0b1110);
    m.row(kStereo)->refresh();
    EXPECT_FALSE(m.row(kStereo)->getState().on);
}

TEST(AudioInputMenuSwitch, TheRowsStayListedWithEveryInputOff) {
    Menu m(scarlett(0));
    EXPECT_TRUE(m.hasItem(AudioInputMenuIds::kTurnOnInputs));
    ASSERT_NE(m.row(kMono), nullptr);
    ASSERT_NE(m.row(kStereo), nullptr);
    EXPECT_FALSE(m.row(kMono)->getState().on);
}

TEST(AudioInputMenuSwitch, TheHostsInputsGetNoSwitches) {
    auto status = scarlett(0b0011);
    status.hosted = true;
    status.deviceName = {};
    Menu m(status);
    EXPECT_EQ(m.row(kMono), nullptr);
    EXPECT_TRUE(m.hasItem(kMono)) << "a native row";
}

TEST(AudioInputMenuSwitch, InputsPastTheEnableLimitGetNoSwitch) {
    Menu m(scarlett(0, 10));
    EXPECT_NE(m.row(kMono + 7), nullptr);
    EXPECT_EQ(m.row(kMono + 8), nullptr);
    EXPECT_NE(m.row(kStereo + 6), nullptr);
    EXPECT_EQ(m.row(kStereo + 8), nullptr);
}

TEST(AudioInputMenuSwitch, AnInterfaceThatGoesAwayDisablesTheSwitches) {
    Menu m(scarlett(0b1111));
    m.now = synth::AudioInputStatus{};
    m.row(kMono)->refresh();
    EXPECT_FALSE(m.row(kMono)->getState().available);
    m.row(kMono)->flipSwitch();
    EXPECT_TRUE(m.flips.empty());
}

TEST(AudioInputMenuSwitch, TheTracksOwnTurnedOffInputKeepsItsTickOnItsRow) {
    Menu m(scarlett(0b0011), input(2, 1));
    ASSERT_NE(m.row(kMono + 2), nullptr);
    EXPECT_TRUE(m.row(kMono + 2)->isTicked());
    EXPECT_EQ(m.row(kMono + 2)->accessibleName(), "In 3, off, selected");
    EXPECT_FALSE(m.hasItem(AudioInputMenuIds::kNotConnected)) << "no second entry for it";
}

TEST(AudioInputMenuSwitch, ATurnedOffInputCannotBePicked) {
    using Kind = synth::ui::AudioInputMenuAction::Kind;
    const auto status = scarlett(0b0111);
    EXPECT_EQ(synth::ui::resolveAudioInputMenuChoice(kMono + 3, status).kind, Kind::Nothing);
    EXPECT_EQ(synth::ui::resolveAudioInputMenuChoice(kStereo + 2, status).kind, Kind::Nothing);
    EXPECT_EQ(synth::ui::resolveAudioInputMenuChoice(kMono + 2, status).kind, Kind::Pick);
}

TEST(AudioInputMenuSwitch, TheTurnOnRowGreysAndSaysWhyOnceEveryInputIsOn) {
    Menu m(scarlett(0b0111));
    auto* turnOn = m.row(AudioInputMenuIds::kTurnOnInputs);
    ASSERT_NE(turnOn, nullptr);
    EXPECT_FALSE(turnOn->hasSwitch());
    EXPECT_TRUE(turnOn->getState().pickable);
    EXPECT_TRUE(turnOn->getTooltip().isEmpty());

    m.now = scarlett(0b1111); // turned on by the switches while the menu is open
    turnOn->refresh();
    EXPECT_FALSE(turnOn->getState().pickable);
    EXPECT_EQ(turnOn->getTooltip(), "Every input is already on");
}

TEST(AudioInputMenuSwitch, TheTurnOnRowGivesNoReasonOnceItsInterfaceIsGone) {
    for (const bool swapped : {false, true}) {
        Menu m(scarlett(0b0111));
        auto* turnOn = m.row(AudioInputMenuIds::kTurnOnInputs);
        ASSERT_NE(turnOn, nullptr);
        m.now = swapped ? scarlett(0b1111) : synth::AudioInputStatus{};
        if (swapped)
            m.now.deviceName = "Another interface";
        turnOn->refresh();
        EXPECT_FALSE(turnOn->getState().available);
        EXPECT_FALSE(turnOn->getState().pickable);
        EXPECT_TRUE(turnOn->getTooltip().isEmpty());
        EXPECT_EQ(turnOn->accessibleName(), "Turn on all its inputs");
    }
}

TEST(AudioInputMenuSwitch, TheVoiceInMenuSwitchesInputsOnInPlaceLikeAnAudioTracks) {
    Menu m(scarlett(0b0001));
    m.showVoiceMenu(input(1, 1));
    ASSERT_NE(m.row(kMono + 1), nullptr);
    EXPECT_FALSE(m.row(kMono + 1)->getState().on);
    EXPECT_FALSE(m.hasItem(AudioInputMenuIds::kNotConnected)) << "its own row already shows the picked, off input";
    m.row(kMono + 1)->flipSwitch();
    ASSERT_EQ(m.flips.size(), 1u);
    EXPECT_EQ(m.flips[0], (std::pair<int, int>{1, 1}));
    EXPECT_FALSE(m.hasItem(AudioInputMenuIds::kWholeMix));
}
