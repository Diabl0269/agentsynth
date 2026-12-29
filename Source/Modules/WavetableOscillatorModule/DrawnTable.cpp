#include "DrawnTable.h"
#include "Modules/Shapes/FewPoints.h"
#include "Modules/Shapes/ShapeFormula.h"
#include "Modules/Shapes/ShapeFormulaGrid.h"
#include "WavetableOscillatorModule.h"
#include <array>
#include <numeric>

namespace wavetable {

using synth::LfoCustomWave;
using synth::shapes::ShapeFormula;

namespace {

constexpr float kFullScale = 32767.0f;
constexpr double kPi = juce::MathConstants<double>::pi;
constexpr int kMaxBuiltFrames = 128; // with the frames "Harmonics" puts between the drawn ones

double xOf(int sample) { return -1.0 + 2.0 * sample / kFrameSize; }

float peakOf(const Cycle& cycle) {
    float peak = 0.0f;
    for (const float v : cycle)
        peak = juce::jmax(peak, std::abs(v));
    return peak;
}

LfoCustomWave waveOfCycle(const Cycle& cycle) {
    using Point = LfoCustomWave::Point;
    const auto line = [&cycle](int count) {
        std::vector<Point> points;
        for (int i = 0; i <= count; ++i) {
            const int at = juce::jmin(kFrameSize - 1, i * kFrameSize / count);
            points.push_back({(float)i / (float)count, 0.5f + 0.5f * juce::jlimit(-1.0f, 1.0f, cycle[(size_t)at])});
        }
        return points;
    };
    LfoCustomWave wave;
    const auto dense = line(512);
    for (const float tolerance : {0.004f, 0.01f, 0.02f})
        if (auto few = synth::shapes::fewPoints(dense, tolerance, 64)) {
            wave.points = std::move(*few);
            break;
        }
    if (wave.points.empty())
        wave.points = line(LfoCustomWave::kMaxPoints - 1);
    wave.sanitise();
    return wave;
}

Cycle cycleOfFormula(const juce::String& text) {
    const auto parsed = ShapeFormula::parse(text);
    if (!parsed.formula.has_value())
        return Cycle((size_t)kFrameSize, 0.0f);
    std::vector<double> xs((size_t)kFrameSize);
    for (int i = 0; i < kFrameSize; ++i)
        xs[(size_t)i] = xOf(i);
    return synth::shapes::ShapeFormulaGrid(*parsed.formula).evaluate(xs, {0.0});
}

// A table is as loud as every other one, so its own peak is what fills the height of a picture.
Cycle cycleOfTable(const Wavetable& table, int frame) {
    const auto& all = table.mips[0];
    const float peak = peakOf(all), scale = peak > 1.0e-9f ? 1.0f / peak : 1.0f;
    const float* from = table.frameData(0, juce::jlimit(0, table.numFrames - 1, frame));
    Cycle cycle(from, from + kFrameSize);
    for (float& v : cycle)
        v *= scale;
    return cycle;
}

juce::var pointsVar(const LfoCustomWave& wave) { return wave.toVar().getProperty("points", {}); }

struct Spectrum {
    std::vector<float> cosine = std::vector<float>((size_t)kMaxHarmonic + 1, 0.0f);
    std::vector<float> sine = std::vector<float>((size_t)kMaxHarmonic + 1, 0.0f);
};

// Levels move in a straight line and phases the short way round; a harmonic only one side has keeps that side's phase.
Spectrum between(const Spectrum& a, const Spectrum& b, float along) {
    Spectrum mixed;
    for (size_t h = 1; h <= (size_t)kMaxHarmonic; ++h) {
        const float levelA = std::hypot(a.cosine[h], a.sine[h]), levelB = std::hypot(b.cosine[h], b.sine[h]);
        const float silent = 1.0e-4f * juce::jmax(levelA, levelB);
        float phaseA = std::atan2(a.cosine[h], a.sine[h]), phaseB = std::atan2(b.cosine[h], b.sine[h]);
        if (levelA <= silent)
            phaseA = phaseB;
        else if (levelB <= silent)
            phaseB = phaseA;
        const float turn = std::remainder(phaseB - phaseA, juce::MathConstants<float>::twoPi);
        const float level = levelA + (levelB - levelA) * along, phase = phaseA + turn * along;
        mixed.cosine[h] = level * std::sin(phase);
        mixed.sine[h] = level * std::cos(phase);
    }
    return mixed;
}

} // namespace

FramePtr DrawnFrame::fromWave(LfoCustomWave wave) {
    auto frame = std::make_shared<DrawnFrame>();
    wave.sanitise();
    frame->drawing = std::move(wave);
    return frame;
}

FramePtr DrawnFrame::fromFormula(const juce::String& text) {
    auto frame = std::make_shared<DrawnFrame>();
    frame->kind = Kind::formula;
    frame->text = text;
    return frame;
}

FramePtr DrawnFrame::fromBuiltIn(int table, int index) {
    auto frame = std::make_shared<DrawnFrame>();
    frame->kind = Kind::builtIn;
    frame->table = table;
    frame->frame = index;
    return frame;
}

FramePtr DrawnFrame::fromCycle(const Cycle& cycle) {
    auto frame = std::make_shared<DrawnFrame>();
    frame->kind = Kind::samples;
    frame->samples.reserve((size_t)kFrameSize);
    for (int i = 0; i < kFrameSize; ++i)
        frame->samples.push_back((std::int16_t)juce::roundToInt(
            kFullScale * (i < (int)cycle.size() ? juce::jlimit(-1.0f, 1.0f, cycle[(size_t)i]) : 0.0f)));
    return frame;
}

Cycle DrawnFrame::cycle() const {
    switch (kind) {
    case Kind::formula:
        return cycleOfFormula(text);
    case Kind::builtIn:
        return cycleOfTable(*WavetableOscillatorModule::builtInTables()[(size_t)table], frame);
    case Kind::samples: {
        Cycle out;
        out.reserve(samples.size());
        for (const auto v : samples)
            out.push_back((float)v / kFullScale);
        return out;
    }
    case Kind::points:
        break;
    }
    Cycle out((size_t)kFrameSize);
    for (int i = 0; i < kFrameSize; ++i)
        out[(size_t)i] = 2.0f * drawing.evaluate((float)i / (float)kFrameSize) - 1.0f;
    return out;
}

LfoCustomWave DrawnFrame::wave() const { return kind == Kind::points ? drawing : waveOfCycle(cycle()); }

bool DrawnFrame::operator==(const DrawnFrame& other) const {
    return kind == other.kind && drawing == other.drawing && text == other.text && table == other.table &&
           frame == other.frame && samples == other.samples;
}

DrawnTable DrawnTable::fromTable(const Wavetable& table, int builtInIndex) {
    DrawnTable drawn;
    const int count = juce::jmin(kMaxFrames, table.numFrames);
    for (int i = 0; i < count; ++i) {
        const int frame = count > 1 ? juce::roundToInt((double)i * (table.numFrames - 1) / (count - 1)) : 0;
        drawn.frames.push_back(builtInIndex >= 0 ? DrawnFrame::fromBuiltIn(builtInIndex, frame)
                                                 : DrawnFrame::fromCycle(cycleOfTable(table, frame)));
    }
    return drawn;
}

bool DrawnTable::operator==(const DrawnTable& other) const {
    return between == other.between &&
           std::equal(frames.begin(), frames.end(), other.frames.begin(), other.frames.end(),
                      [](const FramePtr& a, const FramePtr& b) { return a == b || *a == *b; });
}

// The samples of every frame that keeps them lie in one packed block, little-endian, in the frames' order.
juce::var DrawnTable::toVar() const {
    juce::Array<juce::var> list;
    juce::MemoryOutputStream raw;
    for (const auto& frame : frames) {
        juce::DynamicObject::Ptr one = new juce::DynamicObject();
        switch (frame->kind) {
        case DrawnFrame::Kind::points:
            one->setProperty("points", pointsVar(frame->drawing));
            break;
        case DrawnFrame::Kind::formula:
            one->setProperty("formula", frame->text);
            break;
        case DrawnFrame::Kind::builtIn:
            one->setProperty("table", frame->table);
            one->setProperty("frame", frame->frame);
            break;
        case DrawnFrame::Kind::samples:
            one->setProperty("samples", true);
            for (const auto v : frame->samples)
                raw.writeShort(v);
            break;
        }
        list.add(juce::var(one.get()));
    }
    juce::DynamicObject::Ptr state = new juce::DynamicObject();
    state->setProperty("version", 1);
    state->setProperty("between", between == Between::harmonics ? "harmonics" : "fade");
    state->setProperty("frames", list);
    if (raw.getDataSize() > 0) {
        juce::MemoryOutputStream packed;
        {
            juce::GZIPCompressorOutputStream zip(packed, 6);
            zip.write(raw.getData(), raw.getDataSize());
        }
        state->setProperty("samples", juce::Base64::toBase64(packed.getData(), packed.getDataSize()));
    }
    return juce::var(state.get());
}

std::optional<DrawnTable> DrawnTable::fromVar(const juce::var& state) {
    const auto* list = state.getProperty("frames", {}).getArray();
    if (list == nullptr || list->isEmpty() || list->size() > kMaxFrames || (int)state.getProperty("version", 1) != 1)
        return std::nullopt;

    constexpr size_t kFrameBytes = (size_t)kFrameSize * sizeof(std::int16_t);
    juce::MemoryBlock raw;
    if (const auto text = state.getProperty("samples", {}).toString(); text.isNotEmpty()) {
        juce::MemoryOutputStream packed;
        if (!juce::Base64::convertFromBase64(packed, text))
            return std::nullopt;
        juce::MemoryInputStream in(packed.getData(), packed.getDataSize(), false);
        juce::GZIPDecompressorInputStream unzip(in);
        unzip.readIntoMemoryBlock(raw,
                                  (std::ptrdiff_t)((size_t)kMaxFrames * kFrameBytes)); // never more than a table holds
    }

    DrawnTable drawn;
    drawn.between = state.getProperty("between", {}).toString() == "harmonics" ? Between::harmonics : Between::fade;
    juce::MemoryInputStream samples(raw, false);
    for (const auto& one : *list) {
        if (one.hasProperty("points")) {
            juce::DynamicObject::Ptr wave = new juce::DynamicObject();
            wave->setProperty("points", one["points"]);
            drawn.frames.push_back(DrawnFrame::fromWave(LfoCustomWave::fromVar(juce::var(wave.get()))));
        } else if (one.hasProperty("formula")) {
            const auto text = one["formula"].toString();
            if (!ShapeFormula::parse(text).formula.has_value())
                return std::nullopt;
            drawn.frames.push_back(DrawnFrame::fromFormula(text));
        } else if (one.hasProperty("table")) {
            const int table = one["table"], frame = one["frame"];
            if (!juce::isPositiveAndBelow(table, WavetableOscillatorModule::kNumBuiltIns) ||
                !juce::isPositiveAndBelow(frame, WavetableOscillatorModule::kBuiltInFrames))
                return std::nullopt;
            drawn.frames.push_back(DrawnFrame::fromBuiltIn(table, frame));
        } else if (one.hasProperty("samples")) {
            if (samples.getNumBytesRemaining() < (juce::int64)kFrameBytes)
                return std::nullopt;
            auto frame = std::make_shared<DrawnFrame>();
            frame->kind = DrawnFrame::Kind::samples;
            for (int i = 0; i < kFrameSize; ++i)
                frame->samples.push_back((std::int16_t)samples.readShort());
            drawn.frames.push_back(std::move(frame));
        } else {
            return std::nullopt;
        }
    }
    return drawn;
}

TablePtr buildDrawnTable(const DrawnTable& drawn, const juce::String& name) {
    TableBuilder builder;
    std::vector<Spectrum> spectra(drawn.frames.size());
    for (size_t i = 0; i < spectra.size(); ++i)
        builder.analyseFrame(drawn.frames[i]->cycle().data(), spectra[i].cosine.data(), spectra[i].sine.data());

    const int count = (int)spectra.size();
    const bool harmonics = drawn.between == DrawnTable::Between::harmonics && count > 1;
    const int steps = harmonics ? juce::jmax(1, (kMaxBuiltFrames - 1) / (count - 1)) : 1;
    const int numFrames = (count - 1) * steps + 1;
    auto table = TableBuilder::allocate(numFrames, name, {});
    for (int f = 0; f < numFrames; ++f) {
        const int i = f / steps, step = f % steps;
        if (step == 0) {
            builder.renderFrame(*table, f, spectra[(size_t)i].cosine.data(), spectra[(size_t)i].sine.data(),
                                kMaxHarmonic);
            continue;
        }
        const auto mixed = between(spectra[(size_t)i], spectra[(size_t)i + 1], (float)step / (float)steps);
        builder.renderFrame(*table, f, mixed.cosine.data(), mixed.sine.data(), kMaxHarmonic);
    }
    TableBuilder::normalise(*table);
    TableBuilder::normaliseLoudness(*table, WavetableOscillatorModule::kBuiltInTargetRms,
                                    WavetableOscillatorModule::kBuiltInMaxPeak);
    return TablePtr(std::move(table));
}

namespace {

// One cycle of a sine; harmonic n of a wave reads every nth sample of it, which spares the maths a drag over the
// harmonics of 64 frames would otherwise do again on every move.
const std::array<float, kFrameSize>& sineCycle() {
    static const auto cycle = [] {
        std::array<float, kFrameSize> made{};
        for (int i = 0; i < kFrameSize; ++i)
            made[(size_t)i] = (float)std::sin(2.0 * kPi * i / kFrameSize);
        return made;
    }();
    return cycle;
}

// sin(n*pi*x) and cos(n*pi*x) at sample `i`: x starts at -1, so odd harmonics start half a cycle in.
struct Turn {
    float sine, cosine;
};
Turn turnOf(int n, int i) {
    const auto& cycle = sineCycle();
    const int at = n * i + (n % 2) * kFrameSize / 2;
    return {cycle[(size_t)(at % kFrameSize)], cycle[(size_t)((at + kFrameSize / 4) % kFrameSize)]};
}

struct Parts {
    float sine = 0.0f, cosine = 0.0f;
};
Parts partsOf(const Cycle& cycle, int n) {
    double sine = 0.0, cosine = 0.0;
    for (int i = 0; i < kFrameSize; ++i) {
        const auto turn = turnOf(n, i);
        sine += cycle[(size_t)i] * turn.sine;
        cosine += cycle[(size_t)i] * turn.cosine;
    }
    return {(float)(2.0 / kFrameSize * sine), (float)(2.0 / kFrameSize * cosine)};
}

} // namespace

std::vector<Harmonic> harmonicsOf(const Cycle& cycle) {
    std::vector<Harmonic> all;
    for (int n = 1; n <= kShownHarmonics; ++n) {
        const auto parts = partsOf(cycle, n);
        const float level = std::hypot(parts.sine, parts.cosine);
        all.push_back({level, level > 1.0e-4f ? std::atan2(parts.cosine, parts.sine) : 0.0f});
    }
    return all;
}

Cycle withHarmonics(const Cycle& cycle, const HarmonicChanges& changes) {
    Cycle changed = cycle;
    for (const auto& [index, harmonic] : changes) {
        const auto old = partsOf(cycle, index + 1);
        const float sine = harmonic.level * std::cos(harmonic.phase) - old.sine;
        const float cosine = harmonic.level * std::sin(harmonic.phase) - old.cosine;
        for (int i = 0; i < kFrameSize; ++i) {
            const auto turn = turnOf(index + 1, i);
            changed[(size_t)i] += sine * turn.sine + cosine * turn.cosine;
        }
    }
    if (const float peak = peakOf(changed); peak > 1.0f)
        for (float& v : changed)
            v /= peak;
    return changed;
}

FramePtr tidied(const FramePtr& frame, Tidy tidy) {
    const bool drawn = frame->kind == DrawnFrame::Kind::points;
    auto cycle = frame->cycle();
    auto wave = frame->drawing;
    if (tidy == Tidy::reverse) {
        if (!drawn) {
            std::reverse(cycle.begin() + 1, cycle.end()); // the first sample is x = -1, which is x = 1 as well
            return DrawnFrame::fromCycle(cycle);
        }
        wave.apply(LfoCustomWave::Tool::Reverse);
        return DrawnFrame::fromWave(wave);
    }

    const auto [low, high] = std::minmax_element(cycle.begin(), cycle.end());
    const float lowest = *low, highest = *high, peak = peakOf(cycle);
    const float first = drawn ? 2.0f * wave.points.front().y - 1.0f : cycle.front();
    const float last = drawn ? 2.0f * wave.points.back().y - 1.0f : cycle.back();
    const auto moved = [&](float value, float along) {
        switch (tidy) {
        case Tidy::fullHeight:
            return peak > 1.0e-4f ? value / peak : value;
        case Tidy::centre:
            return value - 0.5f * (lowest + highest);
        case Tidy::joinEnds:
            return value + (first - last) * (along - 0.5f);
        case Tidy::flip:
            return -value;
        case Tidy::reverse:
            break;
        }
        return value;
    };
    if (drawn) {
        for (auto& point : wave.points) {
            point.y = juce::jlimit(0.0f, 1.0f, 0.5f + 0.5f * moved(2.0f * point.y - 1.0f, point.x));
        }
        return DrawnFrame::fromWave(wave);
    }
    for (int i = 0; i < kFrameSize; ++i)
        cycle[(size_t)i] = juce::jlimit(-1.0f, 1.0f, moved(cycle[(size_t)i], (float)i / (float)kFrameSize));
    return DrawnFrame::fromCycle(cycle);
}

} // namespace wavetable
