// Where the ruler's flags go, so that no two ever cover each other: tempo flags and song markers share one row, each
// starts on its own beat (its stem) and ends before the next one, shortening as the room runs out. Pure geometry, no
// component; the ruler paints and hit-tests what comes out. See docs/timeline/ruler.md.
#pragma once

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>
#include <vector>

namespace synth::ui {

constexpr float kFlagStemWidth = 2.0f;
constexpr float kFlagNarrowWidth = 5.0f; // a flag with no room for text keeps this much of its body
constexpr float kFlagGap = 2.0f;

/** What one flag can show in the room it has, widest first. */
enum class FlagContent { Full, Text, Truncated, Marker };

/** How wide a flag is with everything, with its text alone, and with the shortest useful cut of it. */
struct FlagWidths {
    float full = 0.0f;
    float text = 0.0f;
    float truncated = 0.0f;
};

/** One flag to place. `offset` is how far right of its beat the body starts, `width` the body's width. */
struct FlagPlace {
    float anchorX = 0.0f; // the beat: where the stem stands, which never moves
    float offset = 0.0f;
    float width = 0.0f;

    float left() const noexcept { return anchorX + offset; }
    float right() const noexcept { return anchorX + offset + width; }
};

/** The content a body of `width` px has room for. */
FlagContent flagContentFor(float width, const FlagWidths& widths) noexcept;

/** `text` cut to fit a body of `width` px, with an ellipsis; `padding` is what the body takes besides the characters.
 */
juce::String truncatedFlagText(const juce::String& text, float width, float padding, float charWidth);

/** Places flags given by their beats' x (ascending; at one x the first listed stands first) around `obstacles`, the
 *  x-spans something else owns. Two returned bodies never overlap. */
std::vector<FlagPlace> placeFlags(const std::vector<float>& anchors, const std::vector<FlagWidths>& widths,
                                  const std::vector<juce::Range<float>>& obstacles);

/** The same flags while their offsets and widths ease: `moving` is where the easing has them, `resting` where they will
 *  end. A flag still growing or shrinking is held clear of the one before it, and of the next beat unless that flag is
 *  only now appearing (`arriving`), which then waits for it. */
std::vector<FlagPlace> clearMovingFlags(const std::vector<FlagPlace>& moving, const std::vector<FlagPlace>& resting,
                                        const std::vector<bool>& arriving,
                                        const std::vector<juce::Range<float>>& obstacles);

/** A flag that is fading out takes only the room the standing flags `placed` leave at its beat. */
FlagPlace clearLeavingFlag(FlagPlace leaving, const std::vector<FlagPlace>& placed);

} // namespace synth::ui
