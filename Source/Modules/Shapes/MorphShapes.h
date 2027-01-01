// MorphShapes.h -- what every "list of drawn shapes on a morph map" shares: the shape record, the blend weights, the
// versioned JSON of one shape and of a list of them, and the sanitising rules. The Filter's Custom type
// (CustomFilterShapes) and the LFO's Custom wave (LfoCustomShapes) are thin wrappers that add their own curve meaning,
// defaults and format version. Message-thread data; the audio thread only ever sees tables rendered from it.
// The map's directions beyond X, Y and depth (Morph 4, 5 and 6) are here too: their fixed parameters, the cursor over
// them and the one rule for when a direction counts, so the DSP, the displays and the editors never disagree.
#pragma once

#include "Modules/Lfo/LfoCustomWave.h"
#include <array>
#include <atomic>
#include <cmath>
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include <vector>

namespace synth::morph {

constexpr int kExtraDirections = 3; // Morph 4, 5, 6: index 0..2 below
constexpr int kFirstExtraAxis = 3;  // their place in a shape's position (x, y, depth, then these)
constexpr int kMaxMapValues = kFirstExtraAxis + kExtraDirections;

inline constexpr std::array<const char*, kExtraDirections> kExtraValueIds{"morph4", "morph5", "morph6"};
inline constexpr std::array<const char*, kExtraDirections> kExtraSwitchIds{"morph4d", "morph5d", "morph6d"};
inline constexpr std::array<const char*, kExtraDirections> kExtraNames{"Morph 4", "Morph 5", "Morph 6"};

/** The fewest shapes that give extra direction `i` something to separate: K shapes span at most K - 1 directions,
 *  so Morph n needs n + 1. */
constexpr int shapesForExtra(int i) noexcept { return kFirstExtraAxis + i + 2; }

/** `onMask` (bit i: direction i is switched on) with the directions `shapeCount` shapes cannot fill taken out. */
constexpr unsigned effectiveMask(unsigned onMask, int shapeCount) noexcept {
    unsigned mask = 0;
    for (int i = 0; i < kExtraDirections; ++i)
        if (shapeCount >= shapesForExtra(i))
            mask |= onMask & (1u << i);
    return mask;
}

/** A shape's place along `axis`; the middle of the map when it has no value there. */
inline float valueOn(const std::vector<float>& position, int axis) noexcept {
    return axis >= 0 && axis < (int)position.size() ? position[(size_t)axis] : 0.5f;
}

/** Where the cursor is on the extra directions, and which of them are switched on (only while 3D is). */
struct ExtraCursor {
    std::array<float, kExtraDirections> value{0.5f, 0.5f, 0.5f};
    unsigned mask = 0;

    bool has(int i) const noexcept { return (mask & (1u << i)) != 0; }
    bool operator==(const ExtraCursor& o) const noexcept { return mask == o.mask && value == o.value; }

    /** True when a switched-on direction differs by more than `epsilon`, or the switches differ. */
    bool movedFrom(const ExtraCursor& o, float epsilon) const noexcept {
        if (mask != o.mask)
            return true;
        for (int i = 0; i < kExtraDirections; ++i)
            if (has(i) && std::abs(value[(size_t)i] - o.value[(size_t)i]) > epsilon)
                return true;
        return false;
    }
};

/** One drawn shape: a name, a curve in LfoCustomWave's point model and a position on the morph map (each
 *  coordinate in [0, 1]; two used today, more allowed). */
struct Shape {
    juce::String name;
    LfoCustomWave curve;
    std::vector<float> position;
    /** An ARGB the user picked for this dot; empty keeps the palette colour its index gives. */
    std::optional<juce::uint32> colour;
    /** The palette slot the shape wears when it has no picked colour; it stays with the shape when others are added,
     *  inserted or removed. -1 wears the slot of its list index (a list saved without slots). */
    int colourIndex = -1;

    bool operator==(const Shape&) const;
};

constexpr int kMapDimensions = 2; // coordinates the audio path reads
constexpr int kMaxShapes = 64;    // parse cap only; the format itself has no count
constexpr int kMaxNameLength = 64;
constexpr int kMaxUntrustedShapes = 16;     // model-authored patches
constexpr int kMaxUntrustedNameLength = 24; // [A-Za-z0-9 space -] only
constexpr int kMaxUntrustedMapValues = kMaxMapValues;
constexpr float kDefaultDepth = 0.5f; // the third map value of a shape that has none

/** The shape's place on the morph map's third axis: its third position value, or kDefaultDepth. */
inline float depthOf(const std::vector<float>& position) noexcept {
    return position.size() > 2 ? position[2] : kDefaultDepth;
}

inline constexpr float kMinDistance = 0.02f; // see blendWeights

/** w_i = 1 / max(d_i, minDistance)^2.5, normalised, d_i the distance from (x, y) to shape i at (xs[i], ys[i]). The
 * distance floor keeps a cursor sitting on a shape finite while still letting that shape dominate (~1e4 : 1 against a
 * shape a whole map-width away). Writes `count` weights summing to 1. Allocation-free. */
void blendWeights(const float* xs, const float* ys, int count, float x, float y, float* out,
                  float minDistance = kMinDistance) noexcept;

/** blendWeights with a third direction: d_i also counts the distance from `z` to zs[i]. Allocation-free. */
void blendWeights3D(const float* xs, const float* ys, const float* zs, int count, float x, float y, float z, float* out,
                    float minDistance = kMinDistance) noexcept;

/** Each shape's place on every axis, as parallel arrays. */
struct ShapeAxes {
    const float* x = nullptr;
    const float* y = nullptr;
    const float* z = nullptr;
    std::array<const float*, kExtraDirections> extra{};
};

/** The blend at a cursor on every direction that counts: `z` empty while 3D is off (then `extra` is ignored), and
 *  only the extra directions effectiveMask keeps for `count` shapes. With none of them it is blendWeights or
 *  blendWeights3D exactly. Allocation-free. */
void blendWeightsAt(const ShapeAxes& axes, int count, float x, float y, std::optional<float> z,
                    const ExtraCursor& extra, float* out) noexcept;

/** The index of the shape whose position is closest to (x, y): the one that dominates the blend there. `Shapes` is any
 *  list of records with a `position` (morph::Shape, the editor's ShapeItem). 0 for an empty list; a missing coordinate
 *  counts as the map centre. */
template <class Shapes>
int nearestShapeIndex(const Shapes& shapes, float x, float y, std::optional<float> z = {},
                      const ExtraCursor& extra = {}) noexcept {
    const unsigned mask = z.has_value() ? effectiveMask(extra.mask, (int)shapes.size()) : 0u;
    int best = 0;
    float bestDistance = 1.0e9f;
    for (int i = 0; i < (int)shapes.size(); ++i) {
        const auto& p = shapes[(size_t)i].position;
        const float dx = (p.size() > 0 ? p[0] : 0.5f) - x;
        const float dy = (p.size() > 1 ? p[1] : 0.5f) - y;
        const float dz = z.has_value() ? (p.size() > 2 ? p[2] : kDefaultDepth) - *z : 0.0f;
        float d = dx * dx + dy * dy + dz * dz;
        for (int k = 0; k < kExtraDirections; ++k)
            if (mask & (1u << k)) {
                const float de = valueOn(p, kFirstExtraAxis + k) - extra.value[(size_t)k];
                d += de * de;
            }
        if (d < bestDistance) {
            bestDistance = d;
            best = i;
        }
    }
    return best;
}

/** A finite int or double. */
bool isFiniteNumber(const juce::var& v);

/** True when `v` looks like an LfoCustomWave object with at least two points to read. */
bool hasReadableCurve(const juce::var& v);

/** `{"name":..,"position":[..],"curve":{LfoCustomWave::toVar}}`, plus `"colour"` (an ARGB integer) only when the
 *  shape has one and `"colourIndex"` only when it has a slot. */
juce::var shapeToVar(const Shape& shape);

/** The shapes of a JSON list. A shape whose curve is unreadable gets `unreadableCurve`; a non-object entry is dropped;
 *  a missing position stays empty (sanitiseShapes pads it). Trusted input keeps up to kMaxShapes shapes; untrusted
 *  (model) input keeps up to kMaxUntrustedShapes, only the curve points, up to kMaxUntrustedMapValues map coordinates
 *  and a name reduced to kMaxUntrustedNameLength characters of [A-Za-z0-9 space -]. Not sanitised, may be empty. */
std::vector<Shape> shapesFromVar(const juce::var& list, const LfoCustomWave& unreadableCurve, bool untrusted);

/** Caps the count at kMaxShapes, trims and caps names at kMaxNameLength, sanitises each curve, pads every position
 *  with 0.5 up to kMapDimensions and clamps every coordinate to [0, 1] (non-finite centred). A list where any shape has
 *  a colour slot ends with a distinct slot on every shape (assignColourSlots); a list with none keeps none. Leaves an
 * empty list empty: the owner decides its default. */
void sanitiseShapes(std::vector<Shape>& shapes);

/** Gives every shape a distinct colour slot (`colourIndex`) in [0, kMaxShapes): the first shape holding a valid slot
 *  keeps it; every other one takes the lowest free slot, in list order, so a list with no slots gets 0..n-1. `Shapes`
 *  is any list of records with an int `colourIndex` (morph::Shape, the editor's ShapeItem). */
template <class Shapes>
void assignColourSlots(Shapes& shapes) {
    std::vector<bool> taken((size_t)kMaxShapes, false);
    for (auto& shape : shapes) {
        if (shape.colourIndex >= 0 && shape.colourIndex < kMaxShapes && !taken[(size_t)shape.colourIndex])
            taken[(size_t)shape.colourIndex] = true;
        else
            shape.colourIndex = -2; // needs one; -2 so a repeat of a taken slot is not mistaken for its first holder
    }
    size_t next = 0;
    for (auto& shape : shapes) {
        if (shape.colourIndex != -2)
            continue;
        while (next < taken.size() && taken[next])
            ++next;
        shape.colourIndex = next < taken.size() ? (int)next : (int)taken.size() - 1;
        if (next < taken.size())
            taken[next] = true;
    }
}

/** The Morph 4, 5 and 6 parameters a module with a morph map adds after its 3D switch, with the CV each one last
 *  saw. The Filter and the LFO own one each. */
class DirectionParams {
public:
    /** ModuleBase::modulateNormalised: the knob moved by its CV. */
    using Modulate = float (*)(const juce::RangedAudioParameter&, float, float);
    using Values = std::array<float, kExtraDirections>;

    /** Adds, per direction, its value (0..1, middle) and its switch (off) to `processor`. Call once, from the
     *  module's constructor. `attributes` is how the value reads (the module passes its percent text). */
    void addTo(juce::AudioProcessor& processor, const juce::AudioParameterFloatAttributes& attributes) {
        for (size_t i = 0; i < (size_t)kExtraDirections; ++i) {
            processor.addParameter(
                values_[i] = new juce::AudioParameterFloat(
                    kExtraValueIds[i], kExtraNames[i], juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f, attributes));
            processor.addParameter(switches_[i] = new juce::AudioParameterBool(
                                       kExtraSwitchIds[i], juce::String(kExtraNames[i]) + " on", false));
        }
    }

    /** The switched-on directions, whatever the shape count; 0 while 3D is off. */
    unsigned onMask(bool threeD) const noexcept {
        unsigned mask = 0;
        for (size_t i = 0; threeD && i < (size_t)kExtraDirections; ++i)
            if (switches_[i]->get())
                mask |= 1u << i;
        return mask;
    }

    /** The cursor as set on the knobs (no CV). */
    ExtraCursor knobs(bool threeD) const noexcept {
        ExtraCursor c;
        c.mask = onMask(threeD);
        for (size_t i = 0; i < (size_t)kExtraDirections; ++i)
            c.value[i] = values_[i]->get();
        return c;
    }

    /** The cursor with `cv` on top. */
    ExtraCursor modulated(bool threeD, const Values& cv, Modulate modulate) const noexcept {
        ExtraCursor c = knobs(threeD);
        for (size_t i = 0; i < (size_t)kExtraDirections; ++i)
            c.value[i] = modulate(*values_[i], c.value[i], cv[i]);
        return c;
    }

    /** The cursor with the CV of the last block that called storeCv (any thread). */
    ExtraCursor lastModulated(bool threeD, Modulate modulate) const noexcept {
        Values cv{};
        for (size_t i = 0; i < (size_t)kExtraDirections; ++i)
            cv[i] = cv_[i].load(std::memory_order_relaxed);
        return modulated(threeD, cv, modulate);
    }

    /** Audio thread. */
    void storeCv(const Values& cv) noexcept {
        for (size_t i = 0; i < (size_t)kExtraDirections; ++i)
            cv_[i].store(cv[i], std::memory_order_relaxed);
    }

private:
    std::array<juce::AudioParameterFloat*, kExtraDirections> values_{};
    std::array<juce::AudioParameterBool*, kExtraDirections> switches_{};
    std::array<std::atomic<float>, kExtraDirections> cv_{};
};

} // namespace synth::morph
