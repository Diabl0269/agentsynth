#pragma once

// Helpers for the card header chip sweep (CardDepthTests.cpp) and the mixer chip sweep (MixerPanelComponentTests.cpp):
// a temporary native window so a click and a key focus go the way the OS sends them, a state driver, a settled render
// and pixel-box measures. Header-only; not registered in Tests/CMakeLists.txt. Images use SoftwareImageType().
#include "../Layout/NativeWindowTestGuard.h"
#include "TestMode/TestModeInput.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <vector>

// Declared here, not by including BuiltInThemes.h: that header is already near its reach cap.
namespace synth::theme {
std::vector<Theme> builtInThemes();
}

namespace chipsweep {

enum class State { Unlit, Lit, Hover, ClickFocused, KeyFocused };
inline const char* name(State s) {
    switch (s) {
    case State::Unlit:
        return "unlit";
    case State::Lit:
        return "lit";
    case State::Hover:
        return "hover";
    case State::ClickFocused:
        return "focused after a click";
    case State::KeyFocused:
        return "focused by key";
    }
    return "";
}

inline int channelDiff(juce::Colour a, juce::Colour b) {
    return std::max({std::abs((int)a.getRed() - (int)b.getRed()), std::abs((int)a.getGreen() - (int)b.getGreen()),
                     std::abs((int)a.getBlue() - (int)b.getBlue()), std::abs((int)a.getAlpha() - (int)b.getAlpha())});
}

// The box of the pixels in `area` for which `differs` holds; empty when none.
template <class Pred>
inline juce::Rectangle<int> boxOf(const juce::Image& img, juce::Rectangle<int> area, Pred differs) {
    area = area.getIntersection(img.getBounds());
    int x0 = 1 << 20, y0 = 1 << 20, x1 = -1, y1 = -1;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            if (differs(x, y)) {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x);
                y1 = std::max(y1, y);
            }
    return x1 < 0 ? juce::Rectangle<int>() : juce::Rectangle<int>(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

// The colour most pixels of `area` have: the fill of a chip, whatever strokes of the glyph or antialiasing sit on any
// one pixel (a single sampled pixel can land on a glyph stroke).
inline juce::Colour dominantColour(const juce::Image& img, juce::Rectangle<int> area) {
    std::map<juce::uint32, int> counts;
    area = area.getIntersection(img.getBounds());
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            ++counts[img.getPixelAt(x, y).getARGB()];
    juce::uint32 best = 0;
    int bestCount = -1;
    for (const auto& [argb, n] : counts)
        if (n > bestCount) {
            best = argb;
            bestCount = n;
        }
    return juce::Colour(best);
}

inline juce::Point<float> centreOf(juce::Rectangle<int> r) {
    return {(float)r.getX() + (float)r.getWidth() * 0.5f, (float)r.getY() + (float)r.getHeight() * 0.5f};
}

// A temporary native window around `child`, so a click and a key focus go the way the OS sends them. Where there is no
// native window the states fall back to the test seam that shows every ring.
struct Window : juce::Component {
    explicit Window(juce::Component& c)
        : child(c)
        , previousIgnoreOrder(juce::ComponentPeer::ignoreWindowOrderForHitTests) {
        juce::ComponentPeer::ignoreWindowOrderForHitTests = true;
        setSize(c.getWidth(), c.getHeight());
        setOpaque(true);
        addAndMakeVisible(child);
        child.setTopLeftPosition(0, 0);
        if (!nativeWindowsAbortHere() && juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr) {
            addToDesktop(juce::ComponentPeer::windowIsTemporary);
            setVisible(true);
            native = isOnDesktop();
        }
    }
    ~Window() override {
        removeChildComponent(&child);
        if (isOnDesktop())
            removeFromDesktop();
        juce::ComponentPeer::ignoreWindowOrderForHitTests = previousIgnoreOrder;
        synth::ui::setFocusRingsShownForTest(false);
    }
    juce::Component& child;
    const bool previousIgnoreOrder;
    bool native = false;
};

// Puts `button` in `state`; the others are left at rest.
inline void drive(juce::Button& button, State state, Window& window, bool clickable) {
    synth::ui::setFocusRingsShownForTest(false);
    button.setState(juce::Button::buttonNormal);
    const bool toggles = button.getClickingTogglesState();
    if (state == State::Lit && toggles)
        button.setToggleState(true, juce::dontSendNotification);
    if (state == State::Hover)
        button.setState(juce::Button::buttonOver);
    if (state == State::ClickFocused) {
        if (window.native && clickable) {
            juce::String error;
            EXPECT_TRUE(synth::testmode::click(button, synth::testmode::centreOf(button), {}, 1, {}, error)) << error;
            if (toggles && !button.getToggleState())
                button.setToggleState(true, juce::dontSendNotification);
        } else {
            if (toggles)
                button.setToggleState(true, juce::dontSendNotification);
            button.grabKeyboardFocus();
        }
    }
    if (state == State::KeyFocused) {
        if (toggles)
            button.setToggleState(true, juce::dontSendNotification);
        button.grabKeyboardFocus();
    }
    if (!button.hasKeyboardFocus(false) && (state == State::ClickFocused || state == State::KeyFocused))
        synth::ui::setFocusRingsShownForTest(true); // no native window to take focus
    // A press hides focus marks until the next key once an earlier test has installed that watcher (focus-visible);
    // these sweeps measure the ring as it stands after that key.
    synth::ui::resetFocusVisibleForTest();
    synth::ui::ButtonStateEase::stepAllForTest(1.0f);
}

inline void rest(juce::Button& button) {
    synth::ui::setFocusRingsShownForTest(false);
    button.giveAwayKeyboardFocus();
    button.setState(juce::Button::buttonNormal);
    if (button.getClickingTogglesState())
        button.setToggleState(false, juce::dontSendNotification);
    synth::ui::ButtonStateEase::stepAllForTest(1.0f);
}

inline juce::Image render(juce::Component& c) {
    juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    c.paintEntireComponent(g, true);
    return image;
}

// Every tween lands at once, so a render reads the settled state.
struct AnimationsOff {
    AnimationsOff()
        : previous(synth::ui::animationMode()) {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
    }
    ~AnimationsOff() { synth::ui::setAnimationMode(previous); }
    synth::ui::AnimationMode previous;
};

// A lit tile at Rich carries light and shade layers, so its fill is the pixels within this of its colour.
constexpr int kLitTolerance = 70;

// Runs `body(theme, lookAndFeel, label)` for every built-in theme at Soft and at Rich depth.
template <class Body>
inline void forEveryThemeAndDepth(Body body) {
    for (auto theme : synth::theme::builtInThemes())
        for (const auto level : {synth::theme::DepthLevel::Soft, synth::theme::DepthLevel::Rich}) {
            theme.treatment.depth = level;
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(theme);
            body(theme, lf, theme.id.toStdString() + (level == synth::theme::DepthLevel::Rich ? " Rich" : " Soft"));
        }
}

// The lit chip `chip` inside `root` (shown in `window`) is one box, whole, lit with and without keyboard focus (a click
// gives it focus; `clickable` false focuses it by key instead, for a chip whose click does something), and its tile
// stands inside its button with room for the focus ring on all four sides. Returns how many states were measured.
inline int expectLitChipWhole(juce::Component& root, synth::ui::ToolbarButton& chip, const synth::theme::Theme& theme,
                              Window& window, bool clickable) {
    chip.refreshArt();
    const auto tile = root.getLocalArea(&chip, synth::theme::toolbarChipBounds(chip).toNearestInt());
    const auto box = root.getLocalArea(&chip, chip.getLocalBounds());
    int measured = 0;
    juce::Rectangle<int> unfocused;
    for (const auto state : {State::Lit, State::ClickFocused, State::KeyFocused}) {
        SCOPED_TRACE(name(state));
        rest(chip);
        chip.setToggleState(true, juce::dontSendNotification);
        drive(chip, state, window, clickable);
        chip.setToggleState(true, juce::dontSendNotification);
        synth::ui::ButtonStateEase::stepAllForTest(1.0f);
        const auto image = render(root);
        const auto fillColour = dominantColour(image, tile.reduced(2));
        const auto fillBox = boxOf(image, tile.expanded(1), [&](int x, int y) {
            return channelDiff(image.getPixelAt(x, y), fillColour) <= kLitTolerance;
        });
        EXPECT_FALSE(fillBox.isEmpty());
        EXPECT_GE(fillBox.getWidth(), tile.getWidth() - 2) << "the fill reaches the chip's own box";
        EXPECT_GE(fillBox.getHeight(), tile.getHeight() - 2) << "the fill reaches the chip's own box";
        if (state == State::Lit)
            unfocused = fillBox;
        else
            EXPECT_EQ(fillBox, unfocused) << "the lit tile does not shrink while focused";
        ++measured;
    }
    rest(chip);
    // The ring clears the tile: the tile sits inside the button with room for the ring and its gap on every side.
    const auto inset =
        (int)std::ceil(synth::ui::focusRingInset(theme) - synth::ui::kFocusRingGap + synth::ui::kFocusFillGap);
    EXPECT_GE(tile.getX() - box.getX(), inset) << "left";
    EXPECT_GE(tile.getY() - box.getY(), inset) << "top";
    EXPECT_LE(tile.getRight(), box.getRight() - inset) << "right";
    EXPECT_LE(tile.getBottom(), box.getBottom() - inset) << "bottom";
    return measured;
}

constexpr int kBodyTop = 2;
constexpr int kHeaderCentreY = 14;

} // namespace chipsweep
