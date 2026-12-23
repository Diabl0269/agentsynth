#pragma once

// MixerIconColumns.h (docs/mixer/edit-on-canvas.md#icon-columns): the two icon columns at a mixer column's right
// edge. The header and the insert and send rows share these widths, so their icons stand in straight lines.
namespace synth::mixer_columns {

/** The rightmost column: a row's bypass, a send's "x", the header's link glyph. */
inline constexpr int kToggleColumnWidth = 18;
/** Left of it: "Show on canvas" on a row, "Edit on canvas" in the header. */
inline constexpr int kShowColumnWidth = 16;

} // namespace synth::mixer_columns
