#pragma once

namespace synth::ui {

// Toast when a clip nudged by keyboard, pasted or duplicated past the end of its section placement was trimmed to it.
inline constexpr const char* kClipEndTrimmedBySectionToast =
    "This clip now ends at its section's end. Hold Option to make the section longer instead.";
// Toast when an Option copy-drag or an Option paste made the section longer so the whole clip fits.
inline constexpr const char* kSectionGrownForClipToast = "Section made longer to fit the clip.";
// Toast when a clip could not grow past its section placement's edge outside a drag that showed the hint.
inline constexpr const char* kClipEdgeHeldBySectionToast = "To make this clip longer, make the section longer first.";
// Hints beside the pointer while a drag is held at its section placement's edge (SectionLimitHint).
inline constexpr const char* kSectionLimitEdgeHint = "Make the section longer first";
// A plain clip move that the drop would trim.
inline constexpr const char* kSectionLimitMoveHint = "Hold Option to grow the section";
// Hint while a drag is held at the start of the timeline (clips and sections).
inline constexpr const char* kTimelineStartLimitHint = "Starts at bar 1";

} // namespace synth::ui
