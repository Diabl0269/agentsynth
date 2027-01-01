#pragma once

// ReachSweepRightClick.h -- the right-click step of ReachSweepTests.cpp: every button a scene shows gets a real right
// press and release (TestModeInput.h, through the window's peer) and must not be worked by it. A button whose click
// only opens a menu says so (juce::Button::setTriggeredByPopupMenuClicks) and must count that same press as exactly one
// click. The button's onClick is set aside for the press: only whether the press counts as a click is judged, never
// what the click would do to the app.
#include "ReachSweepPress.h"

namespace synth::test::reach {

class RightClickWalker {
public:
    RightClickWalker(MainComponent& mc, SweepFindings& findings, std::string scene, std::function<void()> setup)
        : mc_(mc)
        , findings_(findings)
        , scene_(std::move(scene))
        , setup_(std::move(setup)) {}

    /** Right-clicks each shown button not named in `done`, and names it there (a menu button in `menus` too). */
    void pressAll(std::set<std::string>& done, std::set<std::string>& menus) {
        std::vector<juce::Component::SafePointer<juce::Button>> buttons;
        collect(mc_, buttons);
        size_t pressed = 0;
        for (auto& button : buttons) {
            if (button == nullptr || !button->isShowing())
                continue;
            const auto name = describe(*button);
            const bool opensMenu = button->isTriggeredByPopupMenuClicks();
            if (done.count(name) == 0 && press(*button, name, opensMenu)) {
                done.insert(name);
                if (opensMenu)
                    menus.insert(name);
                ++pressed;
            }
        }
        findings_.walked(scene_, pressed);
    }

private:
    struct Counter final : juce::Button::Listener {
        int clicks = 0;
        void buttonClicked(juce::Button*) override { ++clicks; }
    };

    static void collect(juce::Component& root, std::vector<juce::Component::SafePointer<juce::Button>>& into) {
        for (auto* child : root.getChildren()) {
            if (!child->isVisible())
                continue;
            if (auto* button = dynamic_cast<juce::Button*>(child);
                button != nullptr && button->isEnabled() && !button->getLocalBounds().isEmpty())
                into.emplace_back(button);
            collect(*child, into);
        }
    }

    bool press(juce::Button& button, const std::string& name, bool opensMenu) {
        const auto centre = button.getLocalBounds().getCentre();
        const auto at = mc_.getLocalPoint(&button, centre);
        auto* hit = mc_.getComponentAt(at);
        if (hit != &button && !button.isParentOf(hit))
            return false;
        const juce::Component::SafePointer<juce::Button> alive(&button);
        const auto onClick = std::exchange(button.onClick, nullptr);
        Counter counter;
        button.addListener(&counter);
        const bool on = button.getToggleState();

        juce::String error;
        synth::testmode::MouseStep step{&mc_, at};
        step.button = synth::testmode::Button::right;
        synth::testmode::sendMouse(step, error);
        step.buttonDown = true;
        const bool sent = synth::testmode::sendMouse(step, error);
        synth::test::flushMessageQueue();
        closeMenus();
        step.buttonDown = false;
        synth::testmode::sendMouse(step, error);
        synth::test::flushMessageQueue();

        bool changed = counter.clicks != 0 || alive == nullptr;
        if (!opensMenu && counter.clicks != 0)
            findings_.add(scene_, name, "a right click worked it");
        if (opensMenu && sent && counter.clicks != 1)
            findings_.add(scene_, name, "opens a menu, but a right click did not click it once");
        if (alive != nullptr) {
            if (alive->getToggleState() != on) {
                findings_.add(scene_, name, "a right click flipped it");
                changed = true;
            }
            if (alive->isDown())
                findings_.add(scene_, name, "a right click left it drawn pressed");
            alive->removeListener(&counter);
            alive->onClick = onClick;
        }
        if (auto* modals = juce::ModalComponentManager::getInstanceWithoutCreating();
            modals != nullptr && modals->getNumModalComponents() > 0) {
            modals->cancelAllModalComponents();
            changed = true;
        }
        closeMenus();
        if (changed || alive == nullptr || !alive->isShowing()) {
            setup_();
            synth::test::flushMessageQueue();
        }
        return sent;
    }

    MainComponent& mc_;
    SweepFindings& findings_;
    const std::string scene_;
    const std::function<void()> setup_;
};

} // namespace synth::test::reach
