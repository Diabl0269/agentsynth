#pragma once

#include "UI/Theme/Theme.h"

namespace synth::theme {

// The 1 px edge of a panel that borders the canvas: the floating ones (Mod Matrix, minimap) and the docked side panels
// (AI panel, Undo History, Library). `border` alone is too faint there (about
// 1.35:1 on Obsidian's canvas), so it is mixed half way to the muted text colour, which keeps 2:1 or more on every
// theme.
inline juce::Colour panelEdgeColour(const Colors& c) { return c.border.interpolatedWith(c.textMuted, 0.5f); }

} // namespace synth::theme
