#pragma once

// ShapeFormula.h -- a line of maths that describes a shape: "sin(3*pi*x)*x". A small parser of its own that knows
// numbers, + - * / ^, brackets, a fixed list of functions, pi, x and (for a wavetable) w, and nothing else: there is no
// way to name, call or read anything outside it. The text compiles once to a list of steps, which evaluate() runs for
// one point and ShapeFormulaGrid for many. Never the audio thread: a formula is always drawn into points or a table
// first.
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace synth {
struct LfoCustomWave;
}
namespace synth::shapes {

class ShapeFormula {
public:
    static constexpr int kMaxLength = 50000; ///< characters
    static constexpr int kMaxDepth = 24;     ///< brackets, signs and powers inside one another

    enum class Variables {
        x,    ///< a shape: x runs from -1 to 1 across it
        xAndW ///< a wavetable: w also runs from 0 to 1 through the table
    };

    struct Parsed;
    /** Reads `text`. On a mistake there is no formula and `problem` says what is wrong in plain words; for text that is
     *  empty (or only spaces) both are empty. */
    static Parsed parse(const juce::String& text, Variables variables = Variables::x);

    /** The value at `x`, always a number from -1 to 1: a result that is not a number, or is endless, is 0. */
    float evaluate(double x, double w = 0.0) const noexcept;

    bool usesW() const noexcept { return usesW_; }
    const juce::String& getText() const noexcept { return text_; }

private:
    friend class ShapeFormulaParser;
    friend class ShapeFormulaGrid;

    enum class Op {
        number,
        x,
        w,
        add,
        subtract,
        multiply,
        divide,
        power,
        negate,
        sin,
        cos,
        tan,
        abs,
        sqrt,
        exp,
        log,
        floor,
        sign,
        min,
        max
    };
    struct Step {
        Op op = Op::number;
        double number = 0.0;
    };
    static constexpr bool isValue(Op op) { return op == Op::number || op == Op::x || op == Op::w; }
    static constexpr bool takesTwo(Op op) {
        return (op >= Op::add && op <= Op::power) || op == Op::min || op == Op::max;
    }
    static double applyOne(Op op, double value) noexcept;
    static double applyTwo(Op op, double left, double right) noexcept;
    static float limited(double value) noexcept;

    static constexpr int kMaxStack = 4 * (kMaxDepth + 2);

    juce::String text_;
    std::vector<Step> steps_; ///< postfix order
    bool usesW_ = false;
};

struct ShapeFormula::Parsed {
    std::optional<ShapeFormula> formula;
    juce::String problem;
};

/** The formula as a shape curve: x from -1 to 1 becomes the curve's 0 to 1, a value from -1 to 1 becomes 0 to 1.
 * Straight segments between as few points as keep to the formula (LfoCustomWave::kMaxPoints at most). The last point is
 * the formula's own value at x = 1, so a shape that ends elsewhere than it starts keeps its end. */
LfoCustomWave waveFromFormula(const ShapeFormula& formula, double w = 0.0);

} // namespace synth::shapes
