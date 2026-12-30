#pragma once

#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/SidePane/SidePane.h"
#include "UI/Layout/SpaceClaimingButton.h"
#include "UI/Theme/IconGlyphs.h"
#include <juce_gui_basics/juce_gui_basics.h>

// SidePaneToggleButton.h (docs/layout/side-pane.md): the button at the left end of a tab's own top bar
// that shows or hides that tab's SidePane. Follows the pane it is bound to: on while the pane is open,
// hidden while the pane has no content. A neutral ToolbarButton, like the rest of its bar: the window glyph's left
// strip fills while the pane is open (Glyph::SidePaneOpen).
namespace synth::ui {

class SidePaneToggleButton
    : public SpaceClaimingButton<ToolbarButton>
    , private juce::ChangeListener {
public:
    SidePaneToggleButton();
    ~SidePaneToggleButton() override;

    /** `pane` (nullable) must outlive this button or be unbound first. */
    void bind(SidePane* pane);
    /** Names what the pane shows, for a button that is not a tab's "Side pane". No caption: setCaption() adds one. */
    void setWords(const juce::String& label, const juce::String& hideTooltip, const juce::String& showTooltip,
                  const juce::String& description);
    /** The key text appended to the tooltip, e.g. "Cmd+Shift+B"; empty for none. */
    void setShortcutText(const juce::String& text);

    synth::theme::Glyph currentGlyph() const noexcept {
        return getToggleState() ? synth::theme::Glyph::SidePaneOpen : synth::theme::Glyph::SidePane;
    }
    bool paintsOwnGlyph() const override { return true; }
    void paintOwnGlyph(juce::Graphics& g, juce::Rectangle<float> cell, juce::Colour ink, bool lit) const override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
    void refresh();

    SidePane* pane_ = nullptr;
    juce::String shortcutText_;
    juce::String hideTooltip_ = "Hide side pane";
    juce::String showTooltip_ = "Show side pane";

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SidePaneToggleButton)
};

} // namespace synth::ui
