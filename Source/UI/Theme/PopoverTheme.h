#pragma once

// PopoverTheme.h -- what a popover paints with. A popover opens over a module card, so it has a ground, a hover and a
// line of its own (the theme's popoverGround, popoverHover, popoverEdge). Whatever hosts a popover marks itself with
// markPopoverSurface(); from then on themeOf() answers every component inside it with popoverThemeOf(theme), so a
// shared control (a picker, a curve chip) needs no second palette. docs/layout/card-popovers.md.

#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::theme {

struct PopoverColours {
    juce::Colour ground, hover, edge;
};

/** The three popover colours for a theme file that names none: its own surface lifted toward its text (left alone on a
 *  light theme, which has nowhere lighter to go) and a neutral line that reads 3:1 on its cards. */
PopoverColours derivePopoverColours(const Colors& colours);

/** `theme` as it is inside a popover: surface, surfaceHi and border are the popover's, and the quieter text colours
 *  are lifted until they read there. */
Theme popoverThemeOf(const Theme& theme);

/** Makes `host` (a popover's window or body) and everything inside it paint with the popover theme. */
void markPopoverSurface(juce::Component& host);
bool isInPopover(const juce::Component& comp);

/** The ground under a popover's content. The window round it draws the line, so the content draws none. */
void fillPopoverContent(juce::Graphics& g, const juce::Component& content);

/** A popover's soft shadow for `outline`; it reaches kPopoverShadowReach px past it. Drawn at 1x into an image the
 *  caller keeps, since a grow motion repaints it every frame. */
inline constexpr int kPopoverShadowReach = 24;
void drawPopoverShadow(juce::Graphics& g, const juce::Path& outline);
/** The ground and the 1 px line of a popover. `theme` is the popover's own (themeOf a component inside it). */
void paintPopoverPanel(juce::Graphics& g, const juce::Path& outline, const Theme& theme);

} // namespace synth::theme
