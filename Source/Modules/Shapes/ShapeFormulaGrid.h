#pragma once

// ShapeFormulaGrid.h -- a formula worked out at many points at once: every x of a curve, or every x and w of a
// wavetable. The values are the ones ShapeFormula::evaluate() gives, to the bit; what does not depend on w is worked
// out once for the whole table, which is most of a long formula.
#include "ShapeFormula.h"
#include <atomic>
#include <vector>

namespace synth::shapes {

class ShapeFormulaGrid {
public:
    explicit ShapeFormulaGrid(const ShapeFormula& formula);

    /** The value at every (x, w): all of `xs` for the first of `ws`, then for the next. Allocates; any thread but the
     *  audio thread. Empty when `cancelled` was set before the end. */
    std::vector<float> evaluate(const std::vector<double>& xs, const std::vector<double>& ws,
                                const std::atomic<bool>* cancelled = nullptr) const;

    /** Roughly how many sines evaluate() costs for this many points: the same on every machine. */
    double work(int numX, int numW) const noexcept;

private:
    using Op = ShapeFormula::Op;

    struct Step {
        enum class Kind { constant, variable, apply, keep, keptX, keptW };
        Kind kind;
        Op op = Op::number;
        double number = 0.0;
        size_t slot = 0; ///< keep: where to; keptX, keptW: where from
    };
    using Steps = std::vector<Step>;

    class Columns;
    void split(const ShapeFormula& formula);
    std::vector<double> keptForEachW(const std::vector<double>& ws) const;

    Steps xSteps_;    ///< the parts that depend on x alone, once per x
    Steps wSteps_;    ///< the parts that depend on w alone, once per w
    Steps bothSteps_; ///< the rest, once per x and w; ends with the formula's value
    size_t numKeptX_ = 0, numKeptW_ = 0;
};

} // namespace synth::shapes
