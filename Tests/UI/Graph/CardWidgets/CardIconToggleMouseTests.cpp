// CardIconToggleMouseTests.cpp -- a real right press and release on every icon toggle of a card does nothing but
// move the keys there, and a left click still works each of them.
// Regression test for FRO3274: a right click opened the snapshots panel and flipped the scope, as juce::Button does.
#include "../../Layout/NativeWindowTestGuard.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "TestMode/TestModeInput.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"

#include <gtest/gtest.h>

namespace {

struct ClickCount final : juce::Button::Listener {
    explicit ClickCount(juce::Button& b)
        : button(b) {
        button.addListener(this);
    }
    ~ClickCount() override { button.removeListener(this); }
    void buttonClicked(juce::Button*) override { ++clicks; }
    juce::Button& button;
    int clicks = 0;
};

class CardIconToggleMouse : public NeedsDisplayTest {
protected:
    void SetUp() override {
        NeedsDisplayTest::SetUp();
        ignoreOrder_ = juce::ComponentPeer::ignoreWindowOrderForHitTests;
        juce::ComponentPeer::ignoreWindowOrderForHitTests = true;
    }
    void TearDown() override { juce::ComponentPeer::ignoreWindowOrderForHitTests = ignoreOrder_; }

    static void send(juce::Component& on, juce::Point<int> at, bool down, synth::testmode::Button button) {
        juce::String error;
        synth::testmode::MouseStep step{&on, at, {}, down};
        step.button = button;
        ASSERT_TRUE(synth::testmode::sendMouse(step, error)) << error;
    }
    static void click(juce::Component& on, synth::testmode::Button button) {
        const auto at = on.getLocalBounds().getCentre();
        send(on, at, false, button); // the pointer arrives first
        send(on, at, true, button);
        send(on, at, false, button); // no drag: a synthetic one reads the OS cursor, which is elsewhere
    }

private:
    bool ignoreOrder_ = false;
};

} // namespace

TEST_F(CardIconToggleMouse, ARightClickWorksNoChipAndALeftClickWorksEach) {
    AudioEngine engine;
    GraphEditor editor(engine);
    auto module = synth::AIStateMapper::createModule("Filter");
    ASSERT_NE(module, nullptr);
    ModuleComponent card(module.get(), juce::AudioProcessorGraph::NodeID(1), editor);
    juce::Component host;
    host.setBounds(0, 0, card.getWidth() + 40, card.getHeight() + 40);
    host.addAndMakeVisible(card);
    card.setTopLeftPosition(20, 20);
    host.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    host.setVisible(true);

    std::vector<synth::ui::CardIconToggle*> chips;
    for (auto* child : card.getChildren())
        if (auto* chip = dynamic_cast<synth::ui::CardIconToggle*>(child); chip != nullptr && chip->isVisible())
            chips.push_back(chip);
    ASSERT_GE(chips.size(), 3u) << "the scope, the snapshots and the picture's own";

    for (auto* chip : chips) {
        SCOPED_TRACE(chip->getTitle().toStdString());
        chip->onClick = nullptr; // only the press is judged, not what the chip does to the card
        ClickCount count(*chip);
        const bool on = chip->getToggleState();
        click(*chip, synth::testmode::Button::right);
        EXPECT_EQ(count.clicks, 0) << "a right click worked it";
        EXPECT_EQ(chip->getToggleState(), on);
        EXPECT_FALSE(chip->isDown()) << "and it does not stay drawn pressed";
        click(*chip, synth::testmode::Button::left);
        EXPECT_EQ(count.clicks, 1) << "a left click still does";
    }
}
