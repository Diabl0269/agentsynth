#pragma once

#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>

// ActionGlyphs: the small pictures of actions that appear on more than one surface, each drawn by ONE painter so
// a change of icon is one edit (bug kind action-drift). A painter draws in the largest square that fits `area`,
// centred, in `ink`; `strokeScale` thickens or thins every line (1 = the default weight).
//
// - paintShowOnCanvasGlyph: "show this module on the canvas" -- a ring with four ticks. The track header's, the
//   mixer's, the drum pad's and the mod row's button all call it (not ModDotGlyph::Crosshair, which means "aim
//   at a card" and keeps its own drawing).
// - paintVoiceGlyph: a track's voice mode -- one note (head and stem) for mono, a chord of three heads on one stem for
// poly, the chord outlined
//   for a track that is half and half.
// - paintResponseGlyph: "show the filter's response" -- a low-pass curve (flat, a small bump, then the roll-off) over a
//   baseline. The Filter picture's Show Response icon draws it.
// - paintSpectrumGlyph: "show the spectrum" -- four bars of different heights on a baseline. The Filter picture's Show
//   Spectrum icon draws it.
// - paintSeverityDisc: how serious a message is -- a lit disc holding a rounded "i" (info), "?" (question), triangle
//   with "!" (warning) or "x" (error). Alert boxes and toasts paint it; any other message surface takes the same
//   drawing.
// - paintHeadphonesGlyph: "listen to this alone" (solo) -- a headband over two ear cups. The EQ window's band solo
//   button draws it.
// - paintEqBandTypeGlyph: a Parametric EQ band's type -- a tiny stroked drawing of that type's response curve (bell,
//   shelves, cuts, notch, band pass, tilt). Unlike the others it fills a 7:5 box (not a square) in `area`. Every
//   surface that shows a band's type draws it (the strip chip, the readout, the type pill, the type menu); the name is
//   for tooltips and screen readers.
namespace synth::eq {
enum class BandType; // ParametricEQBandTypes.h
}

namespace synth::ui {

enum class VoiceGlyph { mono, poly, mixed };
enum class SeverityGlyph { info, warning, error, question };

/** "Show what this moves": a source dot with three lines fanning out of it. */
void paintMovesGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, float strokeScale = 1.0f);

void paintShowOnCanvasGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, float strokeScale = 1.0f);

void paintVoiceGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, VoiceGlyph voice,
                     float strokeScale = 1.0f);

void paintHeadphonesGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, float strokeScale = 1.0f);

void paintPowerGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, float strokeScale = 1.0f);

void paintResponseGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, float strokeScale = 1.0f);

void paintSpectrumGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, float strokeScale = 1.0f);

/** Show Envelope Graph: an envelope's outline, up, down to a held level, and away. */
void paintEnvelopeGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, float strokeScale = 1.0f);

/** "Edit this" -- a pencil on the diagonal. A Knowledge note's edit button draws it. */
void paintPencilGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, float strokeScale = 1.0f);

/** "Show the takes of this track" -- three stacked lines of unequal length, filling the square exactly (the ink touches
 *  all four edges of the largest square in `area`) so a number beside it can share its vertical centre. The track
 *  header's takes button draws it. */
void paintTakesGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink);

/** "Remove this" -- a cross. A Knowledge note's delete button draws it. */
void paintCrossGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, float strokeScale = 1.0f);

/** "Add" -- a plus. The Knowledge card's Add button draws it. */
void paintPlusGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, float strokeScale = 1.0f);

/** The lit disc: a round-cornered glyph (warning triangle, info, question, error) on a disc lit from the top left, in
    `ink`, with a fine rim and a soft shadow under the glyph. `cut` is the surface behind it: the mark inside the glyph
    is drawn in it, so it reads as a hole. Alert boxes (64 px) and toasts (22 px) both draw it. `theme` supplies the
   Depth level (none, the default, is Soft): Soft is the disc as described, Flat a plain disc, Rich adds the shared tile
   light (theme/IconTileDepth.h). */
void paintSeverityDisc(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, SeverityGlyph severity,
                       juce::Colour cut, const synth::theme::Theme* theme = nullptr);

/** The glyph of the lit disc on its own, on a 24-unit grid of side `glyphSide` centred on `centre`: the filled body
    (rounded triangle, or circle for info, question and error) in `ink` with the mark cut out in `cut`. The disc painter
    calls it at 52% of the disc; `shadow` adds the small soft shadow under the body (`large` sizes it for a 64 px icon
    rather than a 22 px one). The alert icon's bare glyphs call it too (AlertIconPainter.h). */
void paintSeverityShape(juce::Graphics& g, juce::Point<float> centre, float glyphSide, juce::Colour ink,
                        SeverityGlyph severity, juce::Colour cut, bool shadow, bool large);

/** `paintSeverityShape` in two passes, so a painter can shade the body before the mark is cut: the body (with
    `shadow` under it when given) and then the mark in `cut`. */
void paintSeverityBody(juce::Graphics& g, juce::Point<float> centre, float glyphSide, juce::Colour ink,
                       SeverityGlyph severity, const juce::DropShadow* shadow);
void paintSeverityMark(juce::Graphics& g, juce::Point<float> centre, float glyphSide, SeverityGlyph severity,
                       juce::Colour cut);

/** The body path `paintSeverityShape` fills (the warning triangle is nudged up 1.3 units to look centred), placed
    the same way, so a border drawn round it follows it exactly. */
juce::Path severityBodyPath(SeverityGlyph severity, juce::Point<float> centre, float glyphSide);

void paintEqBandTypeGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, synth::eq::BandType type,
                          float strokeScale = 1.0f);

/** Show Scope: a faint centre line with one cycle of a sine across `area`, the shape of the waveform panel it opens. */
void paintScopeGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink);

/** Snapshots: a rounded square with three dots, the map of stored settings a card opens. `filled`: the module holds
 *  some; else the dots are hollow. */
void paintSnapshotsGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink, bool filled);

} // namespace synth::ui
