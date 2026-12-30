#pragma once

// ReachSweepPress.h -- the press step of ReachSweepTests.cpp: a real mouse press (TestModeInput.h, through the window's
// peer) on the controls of every open focus region, then a real key.
//
// After the press, whatever took keyboard focus shows no ring; after the next key, it does. Both are read from one
// comparison: the window drawn around the focused component after the press and again after the key must differ. A
// painter that asks only for keyboard focus draws the same ring both times, and one that never draws it draws none:
// both fail. The key (F13) does nothing in the app. A left press that opens a menu, popup or dialog is not judged.
// A right press is judged while it is held, with whatever menu it opened still up: the keys are on the pressed control
// or a parent of it and focus marks show, or they are somewhere else and none show.
// Two controls of each class are pressed per region: a ring is painted by a class, not by an instance.
#include "ReachSweepWalk.h"
#include "TestMode/TestModeInput.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include <algorithm>
#include <typeindex>

namespace synth::test::reach {

/** While alive a synthetic press reaches the suite's windows although they are behind the developer's own. */
struct IgnoreWindowOrder {
    const bool previous = juce::ComponentPeer::ignoreWindowOrderForHitTests;
    IgnoreWindowOrder() { juce::ComponentPeer::ignoreWindowOrderForHitTests = true; }
    ~IgnoreWindowOrder() { juce::ComponentPeer::ignoreWindowOrderForHitTests = previous; }
};

/** Motion Off for the scope: a hover or ring fade is on its last frame at once, so two pictures can be compared. */
struct MotionOff {
    const synth::ui::AnimationMode previous = synth::ui::animationMode();
    MotionOff() { synth::ui::setAnimationMode(synth::ui::AnimationMode::off); }
    ~MotionOff() { synth::ui::setAnimationMode(previous); }
};

class PressWalker {
public:
    PressWalker(MainComponent& mc, juce::Component& helper, SweepFindings& findings, std::string scene,
                std::function<void()> setup, synth::testmode::Button button = synth::testmode::Button::left)
        : mc_(mc)
        , helper_(helper)
        , findings_(findings)
        , scene_(std::move(scene))
        , setup_(std::move(setup))
        , button_(button) {}

    /** What a run of presses covered, by region id. */
    struct Coverage {
        std::set<std::string> pressed; // a control of it was pressed
        std::set<std::string> judged;  // ... and a press put the keys on something of it that shows a ring
    };

    /** Presses in every open region and adds what that covered to `covered`. */
    void pressAll(Coverage& covered) {
        std::vector<juce::String> ids;
        for (const auto& region : mc_.getFocusRegionsForTest().getRegions())
            ids.push_back(region.id);
        for (const auto& id : ids) {
            const auto* region = mc_.getFocusRegionsForTest().findById(id);
            if (region == nullptr || region->root == nullptr || !region->isCurrentlyOpen())
                continue;
            int pressed = 0;
            std::map<std::type_index, int> perClass;
            bool overRoot = false;
            auto controls = controlsOf(*region->root);
            if (controls.empty()) { // the toolbar's buttons and the dock's tabs lie over their region's root
                controls = controlsOver(*region->root);
                overRoot = true;
            }
            for (auto& control : controls) {
                if (control == nullptr || !control->isShowing() || perClass[typeid(*control)] >= kPerClass)
                    continue;
                const auto& type = typeid(*control);
                if (press(id, *control, covered.judged)) {
                    ++pressed;
                    ++perClass[type];
                    if (overRoot)
                        putBack();
                }
            }
            if (pressed > 0)
                covered.pressed.insert(id.toStdString());
            findings_.walked(scene_ + " / " + id.toStdString(), (size_t)pressed);
        }
    }

private:
    static constexpr int kPerClass = 2;
    using Safe = juce::Component::SafePointer<juce::Component>;

    static void collect(juce::Component& root, std::vector<Safe>& into) {
        for (auto* child : root.getChildren()) {
            if (!child->isVisible())
                continue;
            if (child->isEnabled() && !child->getLocalBounds().isEmpty() &&
                (child->getWantsKeyboardFocus() || dynamic_cast<juce::Button*>(child) != nullptr ||
                 dynamic_cast<juce::Slider*>(child) != nullptr))
                into.emplace_back(child);
            collect(*child, into);
        }
    }
    static std::vector<Safe> controlsOf(juce::Component& root) {
        std::vector<Safe> found;
        collect(root, found);
        return found;
    }

    std::vector<Safe> controlsOver(juce::Component& root) {
        const auto area = mc_.getLocalArea(&root, root.getLocalBounds());
        std::vector<Safe> found;
        for (auto& control : controlsOf(mc_))
            if (control != &root && !control->isParentOf(&root) &&
                area.contains(mc_.getLocalArea(control, control->getLocalBounds()).getCentre()))
                found.push_back(control);
        return found;
    }

    static juce::Image picture(juce::Component& root, juce::Rectangle<int> area) {
        juce::Image image(juce::Image::ARGB, area.getWidth(), area.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        g.setOrigin(-area.getPosition());
        root.paintEntireComponent(g, false);
        return image;
    }

    // Some pixel is the same in both pictures of the pressed state (so it is not moving on its own) and not after.
    static bool ringCame(const juce::Image& pressed, const juce::Image& pressedAgain, const juce::Image& keyed) {
        for (int y = 0; y < pressed.getHeight(); ++y)
            for (int x = 0; x < pressed.getWidth(); ++x)
                if (pressed.getPixelAt(x, y) == pressedAgain.getPixelAt(x, y) &&
                    pressed.getPixelAt(x, y) != keyed.getPixelAt(x, y))
                    return true;
        return false;
    }

    bool drawnPlainly(juce::Component& f) {
        for (auto* c = &f; c != nullptr; c = c->getParentComponent())
            if (c->getAlpha() < 1.0f)
                return false;
        const auto centre = mc_.getLocalPoint(&f, f.getLocalBounds().getCentre());
        auto* hit = mc_.getComponentAt(centre);
        return hit != nullptr && (hit == &f || f.isParentOf(hit) || hit->isParentOf(&f));
    }

    // The ring of these is drawn by something else, which a press does not turn on: a stop of a bar's own ring (the
    // tempo and time signature readouts: the bar rings them as its keys walk it), and a clip lane, which rings its
    // keyboard clip and has none to ring here.
    static bool ringBelongsElsewhere(juce::Component& f, const std::vector<RingSource>& sources) {
        for (const auto& source : sources) {
            const auto stops = source.stops();
            if (&f != source.owner && std::find(stops.begin(), stops.end(), &f) != stops.end())
                return true;
        }
        const auto* lane = dynamic_cast<synth::ui::TimelineClipLaneArea*>(&f);
        return lane != nullptr && !lane->getKeyboardClip().isValid();
    }

    void putBack() {
        if (auto* modals = juce::ModalComponentManager::getInstanceWithoutCreating())
            modals->cancelAllModalComponents();
        closeMenus();
        setup_();
        synth::test::flushMessageQueue();
    }

    // Presses the middle of `control` and lets go (a button outside itself, so it does not fire). False when the press
    // could not reach it.
    bool press(const juce::String& regionId, juce::Component& control, std::set<std::string>& judged) {
        const auto centre = control.getLocalBounds().getCentre();
        auto* hit = mc_.getComponentAt(mc_.getLocalPoint(&control, centre));
        if (hit != &control && !control.isParentOf(hit))
            return false;
        const auto name = describe(control);
        const bool isButton = dynamic_cast<juce::Button*>(&control) != nullptr;
        const Safe alive(&control), pressed(hit);
        if (!takeFocus(helper_))
            return false;
        synth::ui::resetFocusVisibleForTest();

        const DesktopWatch windows;
        juce::String error;
        synth::testmode::MouseStep step{&mc_, mc_.getLocalPoint(&control, centre)};
        step.button = button_;
        synth::testmode::sendMouse(step, error);
        step.buttonDown = true;
        if (!synth::testmode::sendMouse(step, error)) {
            findings_.add(scene_ + " / " + regionId.toStdString(), name, "could not be pressed", error.toStdString());
            return false;
        }
        const bool isRight = button_ == synth::testmode::Button::right;
        if (isRight) {
            synth::test::flushMessageQueue();
            if (pressed != nullptr)
                judgeRight(regionId, name, *pressed, judged);
            closeMenus();
        }
        if (isButton) {
            step.captured = true;
            step.local = {-60, -60};
            synth::testmode::sendMouse(step, error);
        }
        step.buttonDown = false;
        synth::testmode::sendMouse(step, error);
        synth::test::flushMessageQueue();
        if (!windows.opened().empty() || juce::Component::getCurrentlyModalComponent() != nullptr) {
            putBack();
            return true;
        }
        if (!isRight)
            judge(regionId, name, judged);
        // A press may change the scene (a tab, a closed pane): the next control starts from it as it was.
        if (alive == nullptr || !alive->isShowing())
            putBack();
        return true;
    }

    void judgeRight(const juce::String& regionId, const std::string& name, juce::Component& pressed,
                    std::set<std::string>& judged) {
        const auto where = scene_ + " / " + regionId.toStdString();
        auto* f = juce::Component::getCurrentlyFocusedComponent();
        const bool onPressed = f != nullptr && (f == &pressed || f->isParentOf(&pressed));
        // On a part of it: handed there by its owner (the ring shows; PressFocusSweep.h's table holds those), or by the
        // toolkit from a bare container to its first control, which nobody pressed.
        if (f != nullptr && pressed.isParentOf(f))
            return;
        // The press opened a list in a window of its own (the canvas Add button's), whose search field has the keys
        // now: no ring in this window went astray. Whether that has happened yet depends on the machine.
        if (f != nullptr && f->getTopLevelComponent() != &mc_)
            return;
        if (onPressed != synth::ui::focusMarksShown())
            findings_.add(where, name,
                          onPressed ? "a right press took the keys without a ring"
                                    : "a right press lit a ring somewhere else",
                          f != nullptr ? "the keys are on " + describe(*f) : std::string("nothing has the keys"));
        if (!onPressed && pressed.isEnabled() && pressed.getWantsKeyboardFocus() &&
            pressed.getMouseClickGrabsKeyboardFocus())
            findings_.add(where, name, "a right press left the keys elsewhere",
                          f != nullptr ? describe(*f) : std::string("nothing has the keys"));
        const auto* region = onPressed ? mc_.getFocusRegionsForTest().regionContaining(f) : nullptr;
        if (region == nullptr)
            return;
        // As in judge(): a region's root rings only while something inside it is ringed.
        const auto sources = ringSourcesOf(*region);
        if (f != region->root || std::any_of(sources.begin(), sources.end(), [](const auto& s) { return s.active(); }))
            judged.insert(region->id.toStdString());
    }

    void judge(const juce::String& regionId, const std::string& name, std::set<std::string>& judged) {
        const auto where = scene_ + " / " + regionId.toStdString();
        if (synth::ui::focusMarksShown())
            findings_.add(where, name, "a press left the focus rings on");
        const Safe f(juce::Component::getCurrentlyFocusedComponent());
        if (f == nullptr || f == &helper_ || f->getTopLevelComponent() != &mc_)
            return;
        const auto* region = mc_.getFocusRegionsForTest().regionContaining(f);
        if (region == nullptr || region->root == nullptr)
            return;
        const bool isRoot = f == region->root;
        const bool isText = synth::ui::focusMarksShownOn(f); // the marks are off now: only a text entry says yes
        const auto rootArea = mc_.getLocalArea(region->root, region->root->getLocalBounds());
        auto area = isRoot ? rootArea.expanded(4)
                           : mc_.getLocalArea(f, f->getLocalBounds()).expanded(4).getIntersection(rootArea.reduced(3));
        area = area.getIntersection(mc_.getLocalBounds());
        const bool plain = !area.isEmpty() && drawnPlainly(*f);
        juce::Image pressed, pressedAgain;
        if (plain) {
            pressed = picture(mc_, area);
            pressedAgain = picture(mc_, area);
        }
        deliver(*f, juce::KeyPress(juce::KeyPress::F13Key));
        if (!synth::ui::focusMarksShown())
            findings_.add(where, name, "a key after the press did not bring the focus rings back");
        if (!plain || isText || f == nullptr || !f->hasKeyboardFocus(false))
            return;
        // A region's root shows a ring only while something inside it is ringed (a bar's button, a mixer strip).
        const auto sources = ringSourcesOf(*region);
        if (isRoot && std::none_of(sources.begin(), sources.end(), [](const auto& s) { return s.active(); }))
            return;
        if (ringBelongsElsewhere(*f, sources))
            return;
        const auto focusName = describe(*f);
        if (ringCame(pressed, pressedAgain, picture(mc_, area)))
            judged.insert(region->id.toStdString());
        else
            findings_.add(where, focusName, "looks the same after a press and after the next key", "pressed " + name);
    }

    MainComponent& mc_;
    juce::Component& helper_;
    SweepFindings& findings_;
    const std::string scene_;
    const std::function<void()> setup_;
    const synth::testmode::Button button_;
};

} // namespace synth::test::reach
