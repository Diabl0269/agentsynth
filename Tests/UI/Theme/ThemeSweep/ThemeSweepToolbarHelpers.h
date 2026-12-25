#pragma once

// ThemeSweepToolbarHelpers.h -- what the toolbar-icon theme tests share on top of ThemeSweepRoot.h.

#include "ThemeSweepRoot.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include <vector>

namespace synth::test::theme_sweep {

inline void collectToolbarButtons(juce::Component& parent, std::vector<synth::ui::ToolbarButton*>& out) {
    for (auto* child : parent.getChildren()) {
        if (auto* button = dynamic_cast<synth::ui::ToolbarButton*>(child))
            out.push_back(button);
        collectToolbarButtons(*child, out);
    }
}

} // namespace synth::test::theme_sweep
