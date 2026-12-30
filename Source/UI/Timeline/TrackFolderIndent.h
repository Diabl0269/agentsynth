#pragma once

#include <algorithm>
#include <cmath>

// TrackFolderIndent.h (docs/timeline/track-folders.md#on-the-timeline): how far a track row, and the lane rows under
// it, start in from the left of the header column for the folders around it.
namespace synth::ui {

/** Deeper rows line up with this level, so a deep tree never eats the names. */
constexpr int kMaxIndentedFolderDepth = 4;

/** One level's step in a header column `width` px wide: 5 px in the narrowest column, growing to 10 where there is
 *  room, slowly enough that a deep name never drops under its minimum on the way. */
inline float folderIndentStep(int width) { return std::clamp(5.0f + (float)(width - 208) / 12.0f, 5.0f, 10.0f); }

/** `depth` folders deep; a fraction is a row on its way from one level to the next. */
inline int folderIndentPx(float depth, int width) {
    return (int)std::lround(std::clamp(depth, 0.0f, (float)kMaxIndentedFolderDepth) * folderIndentStep(width));
}

} // namespace synth::ui
