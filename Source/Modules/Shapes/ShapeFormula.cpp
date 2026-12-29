// ShapeFormula.cpp -- the formula's parser (recursive descent, straight to postfix steps), its evaluation and its
// curve.
#include "ShapeFormula.h"
#include "CurveSimplify.h"
#include "Modules/Lfo/LfoCustomWave.h"
#include "ShapeFormulaGrid.h"
#include <array>
#include <cmath>
#include <set>

namespace synth::shapes {

// expression = term (+|- term)*      term  = signed (*|/ signed)*
// signed     = (+|-) signed | power  power = value (^ signed)?      so -x^2 is -(x^2) and 2^3^2 is 2^(3^2)
class ShapeFormulaParser {
public:
    ShapeFormulaParser(const juce::String& text, ShapeFormula::Variables variables)
        : text_(text)
        , at_(text_.getCharPointer())
        , variables_(variables) {}

    ShapeFormula::Parsed run() {
        skipSpaces();
        if (atEnd())
            return {};
        if (text_.length() > ShapeFormula::kMaxLength)
            return {std::nullopt, "This formula is too long: use at most " +
                                      juce::String(ShapeFormula::kMaxLength / 1000) + ",000 characters"};
        const bool read = expression() && finished();
        if (!read)
            return {std::nullopt, problem_};
        out_.text_ = text_.trim();
        return {std::move(out_), {}};
    }

private:
    using Op = ShapeFormula::Op;

    struct Function {
        const char* name;
        Op op;
        int values;
    };
    static constexpr Function kFunctions[] = {
        {"sin", Op::sin, 1},   {"cos", Op::cos, 1}, {"tan", Op::tan, 1}, {"abs", Op::abs, 1},
        {"sqrt", Op::sqrt, 1}, {"exp", Op::exp, 1}, {"log", Op::log, 1}, {"floor", Op::floor, 1},
        {"sign", Op::sign, 1}, {"min", Op::min, 2}, {"max", Op::max, 2},
    };

    struct DepthScope {
        explicit DepthScope(int& depth)
            : depth_(++depth) {}
        ~DepthScope() { --depth_; }
        bool tooDeep() const { return depth_ > ShapeFormula::kMaxDepth; }
        int& depth_;
    };

    bool atEnd() const { return at_.isEmpty(); }
    juce::juce_wchar peek() const { return *at_; }
    void skipSpaces() {
        while (!atEnd() && at_.isWhitespace())
            ++at_;
    }
    bool take(char wanted) {
        if (peek() != (juce::juce_wchar)wanted)
            return false;
        ++at_;
        last_ = juce::String::charToString((juce::juce_wchar)wanted);
        skipSpaces();
        return true;
    }
    bool fail(const juce::String& problem) {
        if (problem_.isEmpty())
            problem_ = problem;
        return false;
    }

    void push(Op op, double number = 0.0) { out_.steps_.push_back({op, number}); }

    bool expression() {
        if (!term())
            return false;
        for (;;) {
            const auto op = peek() == '+' ? Op::add : Op::subtract;
            if (!take('+') && !take('-'))
                return true;
            if (!term())
                return false;
            push(op);
        }
    }

    bool term() {
        if (!signedValue())
            return false;
        for (;;) {
            const auto op = peek() == '*' ? Op::multiply : Op::divide;
            if (!take('*') && !take('/'))
                return true;
            if (!signedValue())
                return false;
            push(op);
        }
    }

    bool signedValue() {
        const DepthScope scope(depth_);
        if (scope.tooDeep())
            return fail("Too many brackets, signs or powers inside one another");
        if (take('+'))
            return signedValue();
        if (take('-')) {
            if (!signedValue())
                return false;
            push(Op::negate);
            return true;
        }
        if (!value())
            return false;
        if (!take('^'))
            return true;
        if (!signedValue())
            return false;
        push(Op::power);
        return true;
    }

    bool value() {
        if (atEnd())
            return fail(last_ == "(" || last_ == "," ? juce::String("A bracket is still open")
                                                     : "Something is missing after " + shortened(last_));
        const auto c = peek();
        if (juce::CharacterFunctions::isDigit(c) || c == '.')
            return number();
        if (isLetter(c))
            return name();
        if (take('('))
            return peek() == ')' ? fail("There is nothing between the brackets") : expression() && closeBracket();
        if (c == ')' && last_.isEmpty())
            return fail("There is a closing bracket too many");
        if (c == ')' || c == ',' || c == '*' || c == '/' || c == '^')
            return fail(last_.isEmpty() || last_ == "(" || last_ == ","
                            ? "Something is missing before " + juce::String::charToString(c)
                            : "Something is missing after " + shortened(last_));
        return fail(unknownCharacter());
    }

    bool closeBracket() {
        if (take(')'))
            return true;
        if (atEnd())
            return fail("A bracket is still open");
        return fail(unexpected());
    }

    bool finished() { return atEnd() || fail(unexpected()); }

    // What stands where an operator, a closing bracket or the end should be.
    juce::String unexpected() const {
        const auto c = peek();
        if (c == ')')
            return "There is a closing bracket too many";
        if (c == ',')
            return "A comma only goes inside min( , ) and max( , ); write decimals with a point";
        if (juce::CharacterFunctions::isDigit(c) || c == '.' || c == '(' || isLetter(c))
            return "Something is missing before " + shortened(wordAt()) + ": use * to multiply";
        return unknownCharacter();
    }

    juce::String unknownCharacter() const {
        return "\"" + juce::String::charToString(peek()) + "\" can't be used here";
    }

    // A run of letters can be as long as the formula, and the message has one line.
    static juce::String shortened(const juce::String& word) {
        constexpr int kLongest = 16;
        return word.length() > kLongest ? word.substring(0, kLongest) + "..." : word;
    }

    static bool isLetter(juce::juce_wchar c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

    // The name, number or character at the reading point, for a message.
    juce::String wordAt() const {
        auto end = at_;
        while (isLetter(*end))
            ++end;
        if (end == at_)
            while (juce::CharacterFunctions::isDigit(*end) || *end == '.')
                ++end;
        if (end == at_)
            ++end;
        return juce::String(at_, end);
    }

    // Read by hand: only digits and one point, so 1e3 and 0x10 are not numbers here.
    bool number() {
        const auto text = wordAt();
        if (text.indexOfChar('.') != text.lastIndexOfChar('.') || text == ".")
            return fail("\"" + shortened(text) + "\" is not a number");
        at_ += text.length();
        last_ = text;
        skipSpaces();
        push(Op::number, text.getDoubleValue());
        return true;
    }

    bool name() {
        const auto word = wordAt();
        const auto lower = word.toLowerCase();
        at_ += word.length();
        skipSpaces();
        for (const auto& f : kFunctions)
            if (lower == f.name)
                return function(f);
        last_ = word;
        if (lower == "x") {
            push(Op::x);
        } else if (lower == "pi") {
            push(Op::number, juce::MathConstants<double>::pi);
        } else if (lower == "w") {
            if (variables_ != ShapeFormula::Variables::xAndW)
                return fail("w only works in a wavetable: use x here");
            out_.usesW_ = true;
            push(Op::w);
        } else {
            return fail("\"" + shortened(word) + "\" is not a known name: try x, pi or sin(x)");
        }
        return true;
    }

    bool function(const Function& f) {
        const juce::String name(f.name);
        const auto example = name + (f.values == 2 ? "(x, 0)" : "(x)");
        if (!take('('))
            return fail(name + " needs brackets: " + example);
        if (peek() == ')')
            return fail(name + " needs a value: " + example);
        for (int i = 0; i < f.values; ++i) {
            if (i > 0 && !take(','))
                return fail(peek() == ')' ? name + " needs two values: " + example
                                          : (atEnd() ? juce::String("A bracket is still open") : unexpected()));
            if (!expression())
                return false;
        }
        if (peek() == ',')
            return fail(name + (f.values == 2 ? " takes two values: " : " takes one value: ") + example);
        if (!closeBracket())
            return false;
        push(f.op);
        return true;
    }

    const juce::String text_;
    juce::CharPointer_UTF8 at_;
    const ShapeFormula::Variables variables_;
    ShapeFormula out_;
    juce::String problem_;
    juce::String last_; // what was read last, for "missing after"
    int depth_ = 0;
};

ShapeFormula::Parsed ShapeFormula::parse(const juce::String& text, Variables variables) {
    return ShapeFormulaParser(text, variables).run();
}

// The stack cannot overflow: a level of nesting leaves at most three values waiting (a sum, a product and a power's
// base, or min's first value), and the parser caps the levels at kMaxDepth. The bound is checked all the same.
float ShapeFormula::evaluate(double x, double w) const noexcept {
    std::array<double, (size_t)kMaxStack> stack{};
    size_t size = 0;
    for (const auto& step : steps_) {
        if (isValue(step.op)) {
            if (size == stack.size())
                return 0.0f;
            stack[size++] = step.op == Op::number ? step.number : (step.op == Op::x ? x : w);
        } else if (takesTwo(step.op)) {
            const double right = stack[--size];
            stack[size - 1] = applyTwo(step.op, stack[size - 1], right);
        } else {
            stack[size - 1] = applyOne(step.op, stack[size - 1]);
        }
    }
    return limited(size == 1 ? stack[0] : 0.0);
}

double ShapeFormula::applyOne(Op op, double value) noexcept {
    switch (op) {
    case Op::negate:
        return -value;
    case Op::sin:
        return std::sin(value);
    case Op::cos:
        return std::cos(value);
    case Op::tan:
        return std::tan(value);
    case Op::abs:
        return std::abs(value);
    case Op::sqrt:
        return std::sqrt(value);
    case Op::exp:
        return std::exp(value);
    case Op::log:
        return std::log(value);
    case Op::floor:
        return std::floor(value);
    case Op::sign:
        return std::isnan(value) ? value : (double)((value > 0.0) - (value < 0.0));
    default:
        return value;
    }
}

double ShapeFormula::applyTwo(Op op, double left, double right) noexcept {
    switch (op) {
    case Op::add:
        return left + right;
    case Op::subtract:
        return left - right;
    case Op::multiply:
        return left * right;
    case Op::divide:
        return left / right;
    case Op::power:
        return std::pow(left, right);
    case Op::min:
        return std::isnan(right) ? right : std::min(left, right);
    case Op::max:
        return std::isnan(right) ? right : std::max(left, right);
    default:
        return left;
    }
}

float ShapeFormula::limited(double value) noexcept {
    return std::isfinite(value) ? (float)juce::jlimit(-1.0, 1.0, value) : 0.0f;
}

LfoCustomWave waveFromFormula(const ShapeFormula& formula, double w) {
    constexpr int kSegments = LfoCustomWave::kTableSize;
    constexpr float kTolerance = 0.005f; // of the 0..1 value range
    std::vector<double> xs((size_t)kSegments + 1);
    for (int k = 0; k <= kSegments; ++k)
        xs[(size_t)k] = -1.0 + 2.0 * (double)k / (double)kSegments;
    auto values = ShapeFormulaGrid(formula).evaluate(xs, {w});
    for (auto& value : values)
        value = 0.5f + 0.5f * value;
    std::set<int> chosen{0, kSegments};
    addPointsWhereLinesMiss(chosen, values, LfoCustomWave::kMaxPoints, kTolerance);
    LfoCustomWave wave;
    for (const int k : chosen)
        wave.points.push_back({(float)k / (float)kSegments, values[(size_t)k], 0.0f});
    wave.sanitise();
    return wave;
}

} // namespace synth::shapes
