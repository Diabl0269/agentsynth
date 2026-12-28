// FormulaFromWave.cpp -- three ways to write a curve as maths, and the choice between them.
//
// Corners: straight stretches are a sum of c*abs(x-p), one per corner, and c*sign(x-p), one per jump.
// Waves:   a greedy fit of a few sines, cosines, corners and jumps, for what was drawn round.
// Stretches: every stretch as its own rise, c*min(max((x-p)/d,0),1), raised to a power where it is bent. Longer, but
//            nothing in it cancels out, so it holds for any number of points.
#include "FormulaFromWave.h"
#include "FormulaNumbers.h"
#include "Modules/Lfo/LfoCustomWave.h"
#include "Modules/Lfo/SmoothCurve.h"
#include "ShapeFormula.h"
#include "ShapeFormulaGrid.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace synth::shapes {

namespace {

constexpr float kExact = 0.004f;     // of the full height: nobody sees the difference in the picture
constexpr double kJumpWidth = 0.001; // in x: a steeper stretch is a jump
constexpr double kNothing = 1.0e-9;

struct Stretch { // in the formula's own units: x and value from -1 to 1
    double x0, y0, x1, y1;
    float bend;
    std::optional<StretchSlopes> smooth; // beside a smooth point
    bool isStraight() const { return bend == 0.0f && !smooth.has_value(); }
    bool isJump() const { return x1 - x0 < kJumpWidth; }
};

// A jump at either end of the curve is left out: the curve plays from just after the first and to just before the last.
std::vector<Stretch> stretchesOf(const LfoCustomWave& wave) {
    std::vector<Stretch> all;
    for (size_t i = 1; i < wave.points.size(); ++i) {
        const auto& a = wave.points[i - 1];
        const auto& b = wave.points[i];
        all.push_back({2.0 * a.x - 1.0, 2.0 * a.y - 1.0, 2.0 * b.x - 1.0, 2.0 * b.y - 1.0, a.bend, {}});
        if (a.smooth || b.smooth)
            all.back().smooth =
                stretchSlopes((int)i - 1, (int)wave.points.size(),
                              [&](int k) -> const LfoCustomWave::Point& { return wave.points[(size_t)k]; });
    }
    while (all.size() > 1 && all.back().isJump())
        all.pop_back();
    while (all.size() > 1 && all.front().isJump())
        all.erase(all.begin());
    return all;
}

/** A sum being written: "a*first-b*second+c". */
class Sum {
public:
    explicit Sum(int decimals)
        : decimals_(decimals) {}

    /** `what` is a product or a function; empty for a plain number. */
    void add(double factor, const juce::String& what) {
        const auto size = plainNumber(std::abs(factor), decimals_);
        if (size == "0")
            return;
        if (factor < 0.0)
            text_ << "-";
        else if (text_.isNotEmpty())
            text_ << "+";
        if (what.isEmpty())
            text_ << size;
        else if (size == "1")
            text_ << what;
        else
            text_ << size << "*" << what;
    }
    /** "x-0.5" */
    juce::String xFrom(double p) const {
        const auto size = plainNumber(std::abs(p), decimals_);
        return size == "0" ? juce::String("x") : (p < 0.0 ? "x+" : "x-") + size;
    }
    juce::String plain(double value) const { return plainNumber(value, decimals_); }
    juce::String text() const { return text_.isEmpty() ? juce::String("0") : text_; }

private:
    int decimals_;
    juce::String text_;
};

/** The curve sampled once, and how far a text is from it. */
class Target {
public:
    static constexpr int kSamples = 1025;

    explicit Target(const LfoCustomWave& wave) {
        for (int i = 0; i < kSamples; ++i) {
            const float phase = (float)i / (float)(kSamples - 1);
            xs_.push_back(2.0 * phase - 1.0);
            // The end of the curve, not the point a jump there leads to.
            values_.push_back(2.0f * wave.evaluate(juce::jmin(phase, 0.9999f)) - 1.0f);
        }
        lowest_ = highest_ = values_;
        const auto widen = [this](int at, float value) {
            if (at < 0 || at >= kSamples)
                return;
            lowest_[(size_t)at] = juce::jmin(lowest_[(size_t)at], value);
            highest_[(size_t)at] = juce::jmax(highest_[(size_t)at], value);
        };
        for (int i = 0; i < kSamples; ++i) {
            widen(i - 1, values_[(size_t)i]);
            widen(i + 1, values_[(size_t)i]);
        }
        // A spike narrower than the samples shows in its point alone.
        for (const auto& point : wave.points) {
            const float at = point.x * (float)(kSamples - 1);
            if (at <= 0.0f || at >= (float)(kSamples - 1))
                continue;
            for (int i = (int)std::floor(at); i <= (int)std::ceil(at); ++i)
                widen(i, 2.0f * point.y - 1.0f);
        }
    }

    // Beside a jump a sample may lie on either side of it, so anything the curve passes between its two neighbours is
    // right.
    float missOf(const juce::String& text) const {
        const auto parsed = ShapeFormula::parse(text);
        if (!parsed.formula.has_value())
            return 1.0f;
        const auto got = ShapeFormulaGrid(*parsed.formula).evaluate(xs_, {0.0});
        float worst = 0.0f;
        for (int i = 0; i < kSamples; ++i) {
            const float value = got[(size_t)i];
            worst = juce::jmax(worst, value - highest_[(size_t)i], lowest_[(size_t)i] - value);
        }
        return 0.5f * worst;
    }

    const std::vector<double>& xs() const { return xs_; }
    const std::vector<float>& values() const { return values_; }

private:
    std::vector<double> xs_;
    std::vector<float> values_, lowest_, highest_;
};

// Fewer decimals read better, and enough of them are always there to be had.
template <typename Write>
FittedFormula fewestDecimals(const Target& target, float goal, int most, Write&& write) {
    FittedFormula best{{}, 1.0f};
    for (int decimals = 2; decimals <= most; ++decimals) {
        FittedFormula next{write(decimals), 1.0f};
        next.miss = target.missOf(next.text);
        if (best.text.isEmpty() || next.miss < best.miss)
            best = next;
        if (best.miss <= goal)
            break;
    }
    return best;
}

juce::String cornersText(const std::vector<Stretch>& stretches, int decimals) {
    Sum sum(decimals);
    std::vector<const Stretch*> sloped;
    std::vector<std::pair<double, double>> jumps; // place, height
    for (const auto& s : stretches) {
        if (s.isJump())
            jumps.emplace_back(0.5 * (s.x0 + s.x1), s.y1 - s.y0);
        else
            sloped.push_back(&s);
    }
    const auto slope = [](const Stretch& s) { return (s.y1 - s.y0) / (s.x1 - s.x0); };
    const double tilt = 0.5 * (slope(*sloped.front()) + slope(*sloped.back()));
    double atStart = -tilt; // what the terms add up to at x = -1
    for (size_t i = 1; i < sloped.size(); ++i) {
        const double factor = 0.5 * (slope(*sloped[i]) - slope(*sloped[i - 1]));
        if (std::abs(factor) < kNothing)
            continue;
        sum.add(factor, "abs(" + sum.xFrom(sloped[i]->x0) + ")");
        atStart += factor * std::abs(-1.0 - sloped[i]->x0);
    }
    for (const auto& [place, height] : jumps) {
        if (std::abs(height) < kNothing)
            continue;
        sum.add(0.5 * height, "sign(" + sum.xFrom(place) + ")");
        atStart -= 0.5 * height;
    }
    sum.add(tilt, "x");
    sum.add(sloped.front()->y0 - atStart, {});
    return sum.text();
}

juce::String stretchesText(const std::vector<Stretch>& stretches, int decimals) {
    Sum sum(decimals);
    double constant = stretches.front().y0;
    for (const auto& s : stretches) {
        const double rise = s.y1 - s.y0;
        if (std::abs(rise) < kNothing)
            continue;
        if (s.isJump()) {
            sum.add(0.5 * rise, "sign(" + sum.xFrom(0.5 * (s.x0 + s.x1)) + ")");
            constant += 0.5 * rise;
            continue;
        }
        const auto along = "min(max((" + sum.xFrom(s.x0) + ")/" + sum.plain(s.x1 - s.x0) + ",0),1)";
        if (s.smooth.has_value()) {
            sum.add(rise * s.smooth->cubed(), along + "^3");
            sum.add(rise * s.smooth->squared(), along + "^2");
            sum.add(rise * s.smooth->plain(), along);
            continue;
        }
        const auto power = sum.plain(1.0 + 4.0 * std::abs((double)s.bend)); // EnvelopeGenerator::shape
        if (power == "1") {
            sum.add(rise, along);
        } else if (s.bend < 0.0f) {
            sum.add(rise, along + "^" + power);
        } else {
            sum.add(-rise, "(1-" + along + ")^" + power);
            constant += rise;
        }
    }
    sum.add(constant, {});
    return sum.text();
}

/** Orthogonal matching pursuit over a fixed list of terms: each round takes the one that explains most of what is
 *  left, then all factors are solved again. */
class WaveFit {
public:
    explicit WaveFit(const Target& target)
        : target_(target) {
        for (int i = 0; i < Target::kSamples; i += kStep) {
            xs_.push_back(target.xs()[(size_t)i]);
            left_.push_back((double)target.values()[(size_t)i]);
        }
        listTerms();
    }

    std::optional<FittedFormula> run() {
        for (int taken = 0; taken < kMostTerms; ++taken) {
            if (!takeBest())
                break;
            if (taken < 1)
                continue; // the plain number and x come first
            double worst = 0.0;
            for (const double miss : left_)
                worst = juce::jmax(worst, std::abs(miss));
            if (worst > 4.0 * kMostMiss)
                continue; // the text cannot be close enough yet; beside a jump the samples miss more than it does
            auto fitted = fewestDecimals(target_, kGoal, 3, [this](int decimals) { return textOf(decimals); });
            if (!best_.has_value() || fitted.miss < best_->miss)
                best_ = fitted;
            if (best_->miss <= kGoal)
                break;
        }
        return best_;
    }

private:
    static constexpr int kStep = 4; // every 4th sample is enough to choose by
    static constexpr int kMostTerms = 14;
    static constexpr int kMostCycles = 32;
    static constexpr float kGoal = 0.01f;

    struct Term {
        enum class Kind { one, x, sin, cos, corner, jump };
        Kind kind;
        double at;                 // cycles, or the place of a corner or jump
        std::vector<double> plain; // its values
        std::vector<double> rest;  // what the terms taken so far do not already give
        double size = 0.0;         // of `plain`, squared
        bool taken = false;
    };

    static double dot(const std::vector<double>& a, const std::vector<double>& b) {
        double sum = 0.0;
        for (size_t i = 0; i < a.size(); ++i)
            sum += a[i] * b[i];
        return sum;
    }

    void list(Term::Kind kind, double at) {
        Term term{kind, at, {}, {}};
        for (const double x : xs_)
            term.plain.push_back(valueOf(kind, at, x));
        term.rest = term.plain;
        term.size = dot(term.plain, term.plain);
        terms_.push_back(std::move(term));
    }

    static double valueOf(Term::Kind kind, double at, double x) {
        constexpr double pi = juce::MathConstants<double>::pi;
        switch (kind) {
        case Term::Kind::one:
            return 1.0;
        case Term::Kind::x:
            return x;
        case Term::Kind::sin:
            return std::sin(at * pi * x);
        case Term::Kind::cos:
            return std::cos(at * pi * x);
        case Term::Kind::corner:
            return std::abs(x - at);
        case Term::Kind::jump:
            return x > at ? 1.0 : (x < at ? -1.0 : 0.0);
        }
        return 0.0;
    }

    void listTerms() {
        list(Term::Kind::one, 0.0);
        list(Term::Kind::x, 0.0);
        for (int k = 1; k <= kMostCycles; ++k) {
            list(Term::Kind::sin, k);
            list(Term::Kind::cos, k);
        }
        for (int i = -48; i <= 48; ++i) {
            list(Term::Kind::corner, i / 50.0);
            list(Term::Kind::jump, i / 50.0);
        }
    }

    Term* next() {
        if (used_.size() < 2)
            return &terms_[used_.size()];
        Term* best = nullptr;
        double most = 1.0e-7;
        for (auto& term : terms_) {
            const double size = dot(term.rest, term.rest);
            if (term.taken || size < 1.0e-4 * term.size)
                continue;
            const double along = dot(term.rest, left_);
            if (const double gain = along * along / size; gain > most) {
                most = gain;
                best = &term;
            }
        }
        return best;
    }

    bool takeBest() {
        auto* term = next();
        if (term == nullptr)
            return false;
        term->taken = true;
        auto unit = term->rest;
        const double length = std::sqrt(dot(unit, unit));
        for (auto& v : unit)
            v /= length;
        const double along = dot(unit, left_);
        for (size_t i = 0; i < left_.size(); ++i)
            left_[i] -= along * unit[i];
        for (auto& other : terms_) {
            if (other.taken)
                continue;
            const double shared = dot(unit, other.rest);
            for (size_t i = 0; i < unit.size(); ++i)
                other.rest[i] -= shared * unit[i];
        }
        used_.push_back(term);
        units_.push_back(std::move(unit));
        alongs_.push_back(along);
        return true;
    }

    // The terms are the units times a triangle of factors, so theirs come out last to first.
    std::vector<double> factors() const {
        std::vector<double> out(used_.size());
        for (size_t i = used_.size(); i-- > 0;) {
            double value = alongs_[i];
            for (size_t j = i + 1; j < used_.size(); ++j)
                value -= dot(units_[i], used_[j]->plain) * out[j];
            out[i] = value / dot(units_[i], used_[i]->plain);
        }
        return out;
    }

    juce::String textOf(int decimals) const {
        Sum sum(decimals);
        const auto factor = factors();
        for (size_t i = 2; i < used_.size(); ++i) {
            const auto& term = *used_[i];
            const auto turns = term.at == 1.0 ? juce::String("pi*x") : juce::String((int)term.at) + "*pi*x";
            const bool corner = term.kind == Term::Kind::corner, jump = term.kind == Term::Kind::jump;
            sum.add(factor[i], corner                         ? "abs(" + sum.xFrom(term.at) + ")"
                               : jump                         ? "sign(" + sum.xFrom(term.at) + ")"
                               : term.kind == Term::Kind::sin ? "sin(" + turns + ")"
                                                              : "cos(" + turns + ")");
        }
        if (factor.size() > 1)
            sum.add(factor[1], "x");
        sum.add(factor[0], {});
        return sum.text();
    }

    const Target& target_;
    std::vector<double> xs_, left_; // left_: the curve less what the terms taken explain
    std::vector<Term> terms_;
    std::vector<Term*> used_;
    std::vector<std::vector<double>> units_;
    std::vector<double> alongs_;
    std::optional<FittedFormula> best_;
};

} // namespace

FittedFormula formulaFromWave(const LfoCustomWave& wave) {
    const auto stretches = stretchesOf(wave);
    const Target target(wave);
    std::optional<FittedFormula> best;
    const auto offer = [&best](FittedFormula next) {
        if (next.miss <= kMostMiss && (!best.has_value() || next.text.length() < best->text.length()))
            best = std::move(next);
    };
    const bool straight =
        std::none_of(stretches.begin(), stretches.end(), [](const auto& s) { return !s.isJump() && !s.isStraight(); });
    if (straight && !(stretches.size() == 1 && stretches.front().isJump()))
        offer(fewestDecimals(target, kExact, 6, [&](int decimals) { return cornersText(stretches, decimals); }));
    // A handful of corners is already as plain as it gets, and exact.
    if (!best.has_value() || stretches.size() > 3)
        if (auto waves = WaveFit(target).run())
            offer(std::move(*waves));
    if (!best.has_value())
        best = fewestDecimals(target, kExact, 6, [&](int decimals) { return stretchesText(stretches, decimals); });
    return *best;
}

} // namespace synth::shapes
