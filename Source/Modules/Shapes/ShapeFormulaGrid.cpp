// ShapeFormulaGrid.cpp -- splitting a formula by what each part depends on, and running the parts over blocks of x.
#include "ShapeFormulaGrid.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace synth::shapes {

namespace {
constexpr size_t kBlock = 64; // x values at a time: the kept parts of the longest formula stay under a few MB

enum Depends : unsigned { nothing = 0, onX = 1, onW = 2, onBoth = 3 };

// Not inside split(): MSVC cannot make a vector of a local struct whose initialisers use local constants.
struct Part {
    unsigned depends = nothing;
    double number = 0.0;
    unsigned parentDepends = onBoth; // the whole formula ends in bothSteps_
};
} // namespace

// A stack of columns, one value per x of the block. An entry is a pointer, so a kept part is read where it lies.
class ShapeFormulaGrid::Columns {
public:
    void clear() noexcept { size_ = 0; }
    void push(const double* column) noexcept { top_[size_++] = column; }
    double* pushOwn() noexcept {
        double* own = room(size_);
        push(own);
        return own;
    }
    const double* pop() noexcept { return top_[--size_]; }

    // The four steps a long sum of sines is made of have a loop of their own; the rest choose per value.
    void apply(Op op, size_t count) noexcept {
        const bool two = ShapeFormula::takesTwo(op);
        const double* right = two ? pop() : nullptr;
        const double* left = pop();
        double* out = pushOwn();
        const auto fill = [&](auto&& value) {
            for (size_t i = 0; i < count; ++i)
                out[i] = value(i);
        };
        if (op == Op::add)
            fill([&](size_t i) { return left[i] + right[i]; });
        else if (op == Op::subtract)
            fill([&](size_t i) { return left[i] - right[i]; });
        else if (op == Op::multiply)
            fill([&](size_t i) { return left[i] * right[i]; });
        else if (op == Op::sin)
            fill([&](size_t i) { return std::sin(left[i]); });
        else if (two)
            fill([&](size_t i) { return ShapeFormula::applyTwo(op, left[i], right[i]); });
        else
            fill([&](size_t i) { return ShapeFormula::applyOne(op, left[i]); });
    }

private:
    double* room(size_t level) noexcept { return room_.data() + level * kBlock; }

    std::array<const double*, (size_t)ShapeFormula::kMaxStack> top_{};
    std::vector<double> room_ = std::vector<double>((size_t)ShapeFormula::kMaxStack * kBlock);
    size_t size_ = 0;
};

ShapeFormulaGrid::ShapeFormulaGrid(const ShapeFormula& formula) { split(formula); }

// Every step is the root of a part, and a part depends on nothing (a constant, worked out here), x, w or both. Each
// goes to the list of what it depends on, in the order it came, so every list is postfix again. Where a part meets one
// that depends on more, its value is kept in a slot that the other list reads. The order of the sums never changes.
void ShapeFormulaGrid::split(const ShapeFormula& formula) {
    const auto& steps = formula.steps_;
    std::vector<Part> parts(steps.size());
    std::vector<size_t> open;
    for (size_t i = 0; i < steps.size(); ++i) {
        auto& part = parts[i];
        const auto op = steps[i].op;
        if (ShapeFormula::isValue(op)) {
            part.depends = op == Op::x ? onX : (op == Op::w ? onW : nothing);
            part.number = steps[i].number;
            open.push_back(i);
            continue;
        }
        const size_t right = open.back();
        if (ShapeFormula::takesTwo(op))
            open.pop_back();
        const size_t left = open.back();
        part.depends = parts[left].depends | parts[right].depends;
        if (part.depends == nothing)
            part.number = right == left ? ShapeFormula::applyOne(op, parts[left].number)
                                        : ShapeFormula::applyTwo(op, parts[left].number, parts[right].number);
        parts[left].parentDepends = parts[right].parentDepends = part.depends;
        open.back() = i;
    }

    const auto listFor = [this](unsigned depends) -> Steps& {
        return depends == onX ? xSteps_ : (depends == onW ? wSteps_ : bothSteps_);
    };
    for (size_t i = 0; i < parts.size(); ++i) {
        const auto& part = parts[i];
        if (part.depends == nothing) {
            if (part.parentDepends != nothing)
                listFor(part.parentDepends).push_back({Step::Kind::constant, Op::number, part.number});
            continue;
        }
        auto& list = listFor(part.depends);
        const auto kind = ShapeFormula::isValue(steps[i].op) ? Step::Kind::variable : Step::Kind::apply;
        list.push_back({kind, steps[i].op});
        if (part.parentDepends == part.depends)
            continue;
        const bool x = part.depends == onX;
        const size_t slot = x ? numKeptX_++ : numKeptW_++;
        list.push_back({Step::Kind::keep, Op::number, 0.0, slot});
        bothSteps_.push_back({x ? Step::Kind::keptX : Step::Kind::keptW, Op::number, 0.0, slot});
    }
}

std::vector<double> ShapeFormulaGrid::keptForEachW(const std::vector<double>& ws) const {
    std::vector<double> kept(ws.size() * numKeptW_);
    std::array<double, (size_t)ShapeFormula::kMaxStack> stack{};
    for (size_t f = 0; f < ws.size(); ++f) {
        size_t size = 0;
        for (const auto& step : wSteps_) {
            if (step.kind == Step::Kind::keep) {
                kept[f * numKeptW_ + step.slot] = stack[--size];
            } else if (step.kind != Step::Kind::apply) {
                stack[size++] = step.kind == Step::Kind::constant ? step.number : ws[f];
            } else if (ShapeFormula::takesTwo(step.op)) {
                const double right = stack[--size];
                stack[size - 1] = ShapeFormula::applyTwo(step.op, stack[size - 1], right);
            } else {
                stack[size - 1] = ShapeFormula::applyOne(step.op, stack[size - 1]);
            }
        }
    }
    return kept;
}

std::vector<float> ShapeFormulaGrid::evaluate(const std::vector<double>& xs, const std::vector<double>& ws,
                                              const std::atomic<bool>* cancelled) const {
    const auto stop = [cancelled] { return cancelled != nullptr && cancelled->load(std::memory_order_relaxed); };
    std::vector<float> values(xs.size() * ws.size());
    const auto keptW = keptForEachW(ws);
    std::vector<double> keptX(numKeptX_ * kBlock);
    Columns columns;
    for (size_t start = 0; start < xs.size(); start += kBlock) {
        const size_t count = std::min(kBlock, xs.size() - start);
        const double* x = xs.data() + start;
        if (stop())
            return {};
        columns.clear();
        for (const auto& step : xSteps_) {
            if (step.kind == Step::Kind::constant)
                std::fill_n(columns.pushOwn(), count, step.number);
            else if (step.kind == Step::Kind::variable)
                columns.push(x);
            else if (step.kind == Step::Kind::keep)
                std::copy_n(columns.pop(), count, keptX.data() + step.slot * kBlock);
            else
                columns.apply(step.op, count);
        }
        for (size_t f = 0; f < ws.size(); ++f) {
            if (stop())
                return {};
            columns.clear();
            for (const auto& step : bothSteps_) {
                if (step.kind == Step::Kind::constant)
                    std::fill_n(columns.pushOwn(), count, step.number);
                else if (step.kind == Step::Kind::keptX)
                    columns.push(keptX.data() + step.slot * kBlock);
                else if (step.kind == Step::Kind::keptW)
                    std::fill_n(columns.pushOwn(), count, keptW[f * numKeptW_ + step.slot]);
                else
                    columns.apply(step.op, count);
            }
            const double* result = columns.pop();
            for (size_t i = 0; i < count; ++i)
                values[f * xs.size() + start + i] = ShapeFormula::limited(result[i]);
        }
    }
    return values;
}

// A sum or a product costs about a twentieth of a sine, anything from the maths library about one.
double ShapeFormulaGrid::work(int numX, int numW) const noexcept {
    const auto cost = [](const Steps& steps) {
        double sum = 0.0;
        for (const auto& step : steps) {
            const bool cheap = step.kind != Step::Kind::apply || step.op == Op::abs || step.op == Op::sign ||
                               step.op == Op::floor || step.op == Op::negate || step.op == Op::sqrt ||
                               (ShapeFormula::takesTwo(step.op) && step.op != Op::power);
            sum += cheap ? 0.05 : 1.0;
        }
        return sum;
    };
    return cost(xSteps_) * numX + cost(wSteps_) * numW + cost(bothSteps_) * numX * numW;
}

} // namespace synth::shapes
