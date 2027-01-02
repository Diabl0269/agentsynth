#pragma once

#include "UI/Theme/Theme.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// DestructiveRow: how a menu or popover row that deletes or removes something looks, in one place: the theme's error
// colour for its words and a bin glyph, an error-tinted hover, and a line above it. A popup menu row is made one with
// destructiveItem / addDestructiveItem (the app's drawPopupMenuItem recognises the marker colour they set); a popover
// that draws its own rows takes the ink, the hover fill and the glyph from here. Every row whose words start with
// "Delete" or "Remove" goes through this (DestructiveRowTests scans for it).
namespace synth::ui {

/** The colour that marks a PopupMenu::Item as destructive. It is the default theme's error red, so a look-and-feel
 *  that does not know the marker still draws the row red. */
inline const juce::Colour kDestructiveRowMarker{0xfee5484d};

inline constexpr int kDestructiveGlyphSize = 14;
inline constexpr int kDestructiveGlyphGap = 6;

/** The words and glyph of a destructive row in `theme` (themeOf(row) inside a popover): the error colour, moved toward
 *  white or black until it reads (4.5:1) on the ground and on the hover fill over it. */
juce::Colour destructiveInk(const synth::theme::Theme& theme);

/** The wash under a hovered or keyboard-highlighted destructive row. */
juce::Colour destructiveHoverFill(const synth::theme::Theme& theme);

/** A bin, filling the largest square that fits `area`. */
void paintBinGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink);

juce::PopupMenu::Item destructiveItem(juce::PopupMenu::Item item);

/** Appends `item` as a destructive row, with a line above it unless the row before it is destructive too. */
void addDestructiveItem(juce::PopupMenu& menu, juce::PopupMenu::Item item);
void addDestructiveItem(juce::PopupMenu& menu, int itemId, const juce::String& text, bool enabled = true);
void addDestructiveItem(juce::PopupMenu& menu, const juce::String& text, std::function<void()> action,
                        bool enabled = true);

} // namespace synth::ui
