#pragma once

// The button that opens a source's readout panel, and the one open panel's life: toggle, focus, close when its place
// goes away, and the refresh on the canvas's own 30 Hz tick (no timer of its own). docs/layout/visualizers.md.

#include "ModReadoutPanel.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class GraphEditor;

namespace synth::ui {

class ModDotPanelFrame;

class ModReadoutTrigger final : public CardIconToggle {
public:
    ModReadoutTrigger(GraphEditor& editor, const juce::String& name);
    ~ModReadoutTrigger() override;

    /** Which cables the panel lists; asked on every refresh. */
    std::function<ModReadoutQuery()> query;
    /** The screen area the panel opens beside (the card, level with this button); this button's own without it. */
    std::function<juce::Rectangle<int>()> anchorArea;
    /** A press at this screen point leaves the panel open (the curve being drawn). */
    std::function<bool(juce::Point<int>)> keepOpenAt;
    /** Keys the panel does not use go here (a window's own relay); the app's relay without it. */
    std::function<bool(const juce::KeyPress&)> onAppShortcut;

    /** Greys the button, and says why, when there is no knob to show. */
    void syncAvailability();

    bool isOpen() const noexcept { return panel_ != nullptr && !closing_; }
    ModReadoutPanel* panel() const noexcept { return closing_ ? nullptr : panel_.getComponent(); }
    void toggle(bool byKeyboard);
    /** Closes the panel; the keys come back here when the panel held them. */
    void close();
    /** One refresh: new values, or closed when the button is hidden, scrolled away, moved or has no knob left. */
    void sync();

    bool keyPressed(const juce::KeyPress& key) override;
    /** Empty while the panel is open: the tip would sit over or behind it. */
    juce::String getTooltip() override;

    GraphEditor& editor() const noexcept { return editor_; }

private:
    void open(bool byKeyboard);
    void panelGone();

    GraphEditor& editor_;
    juce::Component::SafePointer<ModReadoutPanel> panel_;
    juce::Component::SafePointer<juce::Component> frame_;
    juce::Point<int> openedAt_;
    bool closing_ = false;
    bool keyClick_ = false;
};

/** The canvas's 30 Hz tick: refreshes the open readout of `editor`, if any. */
void tickModReadout(GraphEditor& editor);
/** The open readout's trigger, or null. */
ModReadoutTrigger* openModReadout();

namespace test_hooks {
/** When set, a trigger hands its panel here instead of opening a window; the panel lives as long as the caller keeps
 *  it. */
std::function<void(std::unique_ptr<ModReadoutPanel>)>& modReadoutLauncherForTest();
} // namespace test_hooks

} // namespace synth::ui
