#pragma once

// CurveGrid.h -- the lines behind a curve editor's curve, as whoever describes them hands them over: a grid its points
// may snap to (CurveEditorComponent::setGrid) and labelled guides (setAxisGuides). Without the editor itself.
#include <functional>
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace synth::ui::curvegrid {

/** One vertical line of an explicit grid (notes, harmonics: not a fixed step). */
struct GridLine {
    /** How strongly it is drawn: landmark 1.5 px and bright, snap 1 px and faint, outOfKey dotted at about half
     *  the snap alpha (never snapped to). */
    enum class Tier { landmark, snap, outOfKey };
    /** The second cue after brightness: note lines lean to the accent, harmonic lines to a second hue. */
    enum class Kind { neutral, note, harmonic };
    double x = 0.0;
    Tier tier = Tier::snap;
    Kind kind = Kind::neutral;
    juce::String name;  ///< what the pointer label reads ("A4 . 440 Hz"); empty asks CurveGrid::xName
    juce::String label; ///< drawn along the top while it does not collide with another label; may be empty
};

/** `xDivisions`/`yDivisions`: how many even cells `paintGrid` draws when a grid is set (a
 *  vertical line at every `1/xDivisions` of the visible range, horizontal at every
 *  `1/yDivisions` of the level range); 0 draws no lines on that axis and leaves it free. A positive `xStep`
 *  replaces the even x cells with lines at `xOrigin + k * xStep` in model units (a log axis whose octaves are not a
 *  whole number of cells); a non-empty `xLines` replaces both. */
struct CurveGrid {
    int xDivisions = 4;
    int yDivisions = 2;
    double xStep = 0.0;
    double xOrigin = 0.0;
    std::vector<GridLine> xLines; ///< ascending x
    /** Whether a drag or a key snaps along each axis; the lines are drawn either way. */
    bool snapX = true;
    bool snapY = true;
    /** The level drawn as the landmark among the horizontal lines; unset: the middle line (yDivisions even). */
    std::optional<float> yLandmark;
    /** What a line is called when the pointer is on it ("1.2 kHz"); empty draws no hover label. */
    std::function<juce::String(double x)> xName;
    std::function<juce::String(float level)> yName;
};

/** One labelled guide line: `position` is in model units along x, or a level in [0, 1] along y. */
struct AxisGuide {
    double position = 0.0;
    juce::String label;
    bool emphasised = false; // drawn brighter (a zero line)
};
/** A faint line between the guides that a zoomed view has room for; the alphas ease it and its label in. */
struct FineGuide {
    double position = 0.0;
    juce::String label;
    float alpha = 0.0f;
    float labelAlpha = 0.0f;
};
struct AxisGuides {
    std::vector<AxisGuide> x;
    std::vector<AxisGuide> y;
    /** The finer lines across `from`..`to` at `pxPerUnit` pixels for 1 along x. Asked only while zoomed. */
    std::function<std::vector<FineGuide>(double from, double to, double pxPerUnit)> fineX;
};

} // namespace synth::ui::curvegrid
