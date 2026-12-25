#pragma once

#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/SpaceClaimingButton.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** The "Dock back" button: the arrow-into-a-window icon on a neutral chip, a Tab stop with the shared focus ring, named
 *  and tooltipped with its key. Compact, as most panels' toolbars are; the Timeline gives it its own bar's size. Space
 *  presses it only while it has focus, never as a window-wide shortcut. Owned by whoever hands it to a panel (a
 *  DetachablePanelHost, the Mixer's second window). */
class DockBackButton : public SpaceClaimingButton<ToolbarButton> {
public:
    DockBackButton()
        : SpaceClaimingButton<ToolbarButton>("dockBack") {
        setLabel("Dock back", false);
        setLook(ToolbarButtonLook::Neutral);
        setLayout(ToolbarButtonLayout::InlineCompact);
        setIcon(synth::theme::Icon::ActionDockBack, ToolbarGroup::View);
        setTooltip("Dock back  (Esc)");
        setWantsKeyboardFocus(true);
    }
};

} // namespace synth::ui
