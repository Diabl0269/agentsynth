#pragma once

#include <functional>
#include <vector>

// The seam that lets the drum machine grid edit a pattern that is not a clip in the song: the Drum Sequencer's card
// keeps the pattern in a scratch TimelineDoc and hears about every edit here. docs/modules/drum-sequencer.md#the-card.
namespace synth::ui {

/** Where a change of the grid's height is: `starting` before it grows or folds, `moving` on each frame, `landed` at
 *  rest. */
enum class DrumHeightStage { starting, moving, landed };

/** The row under the lane chips where a host shows the picked drum's own controls. */
inline constexpr int kDrumHostFieldsRow = 26;

struct DrumPatternHost {
    /** A hit the playing pass adds, or is fading: `alpha` 0..1. */
    struct AddedHit {
        int pitch = 0;
        int step = 0;
        float alpha = 0.0f;
    };

    /** Required: runs `edit`, which changes the scratch document, and stores the result as one undo step. */
    std::function<void(const std::function<void()>& edit)> record;
    /** Required: puts the stored pattern back into the scratch document after an undo the grid asked for. */
    std::function<void()> reload;
    /** The grid's patternHeight() is about to change, changed, or came to rest. */
    std::function<void(DrumHeightStage)> heightMoved;
    /** The page, the grid's length or the picked drum changed. */
    std::function<void()> changed;
    /** The keyboard's cell went to another page than the one shown, so the grid is about to turn to it. */
    std::function<void()> pageTurnedByKeys;
    /** How strongly the hit at (pitch, step) shows, 1 at rest: below 1 for one the playing pass skips. */
    std::function<float(int pitch, int step)> hitShare;
    std::function<const std::vector<AddedHit>&()> addedHits;
    /** The widths of the host's own tools beside Hear notes and at the right end of that row, and of its fields at the
     *  right end of the pattern row. */
    int toolsWidth = 0;
    int toolsRightWidth = 0;
    int patternRowRightWidth = 0;
};

inline void tellHost(const DrumPatternHost* host, DrumHeightStage stage) {
    if (host != nullptr && host->heightMoved)
        host->heightMoved(stage);
}

} // namespace synth::ui
