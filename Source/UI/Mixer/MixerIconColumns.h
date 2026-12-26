#pragma once

// MixerIconColumns.h (docs/mixer/edit-on-canvas.md#icon-columns): the icon columns at a mixer column's right
// edge. The header and the insert and send rows share these widths, so their icons stand in straight lines.
namespace synth::mixer_columns {

/** The rightmost column: a row's delete cross, the header's link glyph. A row's bypass takes the same width. */
inline constexpr int kToggleColumnWidth = 18;
/** Left of it: "Show on canvas" on an insert row, "Edit on canvas" in the header. */
inline constexpr int kShowColumnWidth = 16;
/** Set on a row's own buttons and knobs: hidden at rest, shown while the control (or its row) holds the keys, and
 *  captioned by the row's painted name. The layout and keyboard sweeps read it. */
inline constexpr const char* kRowIconProperty = "mixerRowIcon";

} // namespace synth::mixer_columns
