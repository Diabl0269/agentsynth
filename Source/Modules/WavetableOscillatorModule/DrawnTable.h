#pragma once

// DrawnTable.h -- a wavetable made by hand: up to 64 frames, each drawn, typed as a formula, taken from a built-in
// table or kept as samples (from a file, or after a harmonic was changed), and how the sound moves from one to the
// next. A value: frames are shared and never change, so copies (the editor's undo steps) cost next to nothing. Message
// thread.
#include "Modules/Lfo/LfoCustomWave.h"
#include "WavetableTableBuilder.h"
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace wavetable {

/** One wave: kFrameSize samples, -1 to 1. */
using Cycle = std::vector<float>;

struct DrawnFrame {
    enum class Kind { points, formula, builtIn, samples };

    static std::shared_ptr<const DrawnFrame> fromWave(synth::LfoCustomWave wave);
    /** `text` must read as a formula of x. */
    static std::shared_ptr<const DrawnFrame> fromFormula(const juce::String& text);
    static std::shared_ptr<const DrawnFrame> fromBuiltIn(int table, int frame);
    static std::shared_ptr<const DrawnFrame> fromCycle(const Cycle& cycle);

    Cycle cycle() const;
    /** The wave with as few points as it can be drawn with; the drawing itself for one that was drawn. */
    synth::LfoCustomWave wave() const;
    bool operator==(const DrawnFrame& other) const;

    Kind kind = Kind::points;
    synth::LfoCustomWave drawing;      ///< points
    juce::String text;                 ///< formula
    int table = 0, frame = 0;          ///< builtIn
    std::vector<std::int16_t> samples; ///< samples
};
using FramePtr = std::shared_ptr<const DrawnFrame>;

struct DrawnTable {
    static constexpr int kMaxFrames = 64;

    enum class Between {
        fade,     ///< one frame fades into the next
        harmonics ///< each harmonic's level and phase move from one frame's to the next's
    };

    std::vector<FramePtr> frames;
    Between between = Between::fade;

    /** Every frame of a table (of a longer one, kMaxFrames spread evenly over it): by reference for a built-in one
     * (`builtInIndex` >= 0), else its samples. */
    static DrawnTable fromTable(const Wavetable& table, int builtInIndex);

    bool operator==(const DrawnTable& other) const;
    juce::var toVar() const;
    /** Nothing unless `state` is a whole table of this kind: 1 to kMaxFrames frames, each of which reads. */
    static std::optional<DrawnTable> fromVar(const juce::var& state);
};

/** The table `drawn` plays as. At most some tens of milliseconds. */
TablePtr buildDrawnTable(const DrawnTable& drawn, const juce::String& name);

// ---------- one wave's harmonics ----------

inline constexpr int kShownHarmonics = 32;

struct Harmonic {
    float level = 0.0f; ///< 0 to 1: a full-height sine alone is 1
    float phase = 0.0f; ///< -pi to pi, from sin(n*pi*x)
};
/** The first kShownHarmonics; [0] is the first harmonic. */
std::vector<Harmonic> harmonicsOf(const Cycle& cycle);
using HarmonicChanges = std::map<int, Harmonic>; ///< by index, 0 the first harmonic
/** `cycle` with those harmonics changed, made lower as a whole when it would pass full height. */
Cycle withHarmonics(const Cycle& cycle, const HarmonicChanges& changes);

// ---------- Tidy up ----------

enum class Tidy { fullHeight, centre, joinEnds, reverse, flip };
FramePtr tidied(const FramePtr& frame, Tidy tidy);

} // namespace wavetable
