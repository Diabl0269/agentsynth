// MorphShapes.cpp -- blend weights, JSON and sanitising shared by the Filter's and the LFO's shape lists.
#include "MorphShapes.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace synth::morph {

namespace {
constexpr float kDistancePower = 2.5f;
} // namespace

bool isFiniteNumber(const juce::var& v) {
    return (v.isDouble() || v.isInt() || v.isInt64()) && std::isfinite((double)v);
}

bool Shape::operator==(const Shape& other) const {
    return name == other.name && curve == other.curve && position == other.position && colour == other.colour &&
           colourIndex == other.colourIndex;
}

void blendWeights(const float* xs, const float* ys, int count, float x, float y, float* out,
                  float minDistance) noexcept {
    float sum = 0.0f;
    for (int s = 0; s < count; ++s) {
        const float dx = x - xs[s];
        const float dy = y - ys[s];
        const float d = juce::jmax(minDistance, std::sqrt(dx * dx + dy * dy));
        out[s] = 1.0f / std::pow(d, kDistancePower);
        sum += out[s];
    }
    for (int s = 0; s < count; ++s)
        out[s] /= sum;
}

void blendWeights3D(const float* xs, const float* ys, const float* zs, int count, float x, float y, float z, float* out,
                    float minDistance) noexcept {
    float sum = 0.0f;
    for (int s = 0; s < count; ++s) {
        const float dx = x - xs[s];
        const float dy = y - ys[s];
        const float dz = z - zs[s];
        const float d = juce::jmax(minDistance, std::sqrt(dx * dx + dy * dy + dz * dz));
        out[s] = 1.0f / std::pow(d, kDistancePower);
        sum += out[s];
    }
    for (int s = 0; s < count; ++s)
        out[s] /= sum;
}

void blendWeightsAt(const ShapeAxes& axes, int count, float x, float y, std::optional<float> z,
                    const ExtraCursor& extra, float* out) noexcept {
    const unsigned mask = z.has_value() ? effectiveMask(extra.mask, count) : 0u;
    if (mask == 0u) {
        if (z.has_value())
            blendWeights3D(axes.x, axes.y, axes.z, count, x, y, *z, out);
        else
            blendWeights(axes.x, axes.y, count, x, y, out);
        return;
    }
    float sum = 0.0f;
    for (int s = 0; s < count; ++s) {
        const float dx = x - axes.x[s];
        const float dy = y - axes.y[s];
        const float dz = *z - axes.z[s];
        float squared = dx * dx + dy * dy + dz * dz;
        for (int k = 0; k < kExtraDirections; ++k)
            if (mask & (1u << k)) {
                const float de = extra.value[(size_t)k] - axes.extra[(size_t)k][s];
                squared += de * de;
            }
        out[s] = 1.0f / std::pow(juce::jmax(kMinDistance, std::sqrt(squared)), kDistancePower);
        sum += out[s];
    }
    for (int s = 0; s < count; ++s)
        out[s] /= sum;
}

bool hasReadableCurve(const juce::var& v) {
    const auto* obj = v.getDynamicObject();
    if (obj == nullptr)
        return false;
    const juce::var pts = obj->getProperty("points");
    return pts.isArray() && pts.getArray()->size() >= LfoCustomWave::kMinPoints;
}

juce::var shapeToVar(const Shape& shape) {
    auto* so = new juce::DynamicObject();
    so->setProperty("name", shape.name);
    juce::Array<juce::var> pos;
    for (float c : shape.position)
        pos.add((double)c);
    so->setProperty("position", juce::var(pos));
    so->setProperty("curve", shape.curve.toVar());
    if (shape.colour.has_value())
        so->setProperty("colour", (juce::int64)*shape.colour);
    if (shape.colourIndex >= 0)
        so->setProperty("colourIndex", shape.colourIndex);
    return juce::var(so);
}

std::vector<Shape> shapesFromVar(const juce::var& list, const LfoCustomWave& unreadableCurve, bool untrusted) {
    std::vector<Shape> out;
    if (!list.isArray())
        return out;
    const int maxShapes = untrusted ? kMaxUntrustedShapes : kMaxShapes;
    const int maxPosition = untrusted ? kMaxUntrustedMapValues : std::numeric_limits<int>::max();
    for (const auto& sv : *list.getArray()) {
        const auto* so = sv.getDynamicObject();
        if (so == nullptr)
            continue;
        Shape shape;
        shape.name = so->getProperty("name").toString();
        if (untrusted)
            shape.name = shape.name
                             .retainCharacters("abcdefghijklmnopqrstuvwxyz"
                                               "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                               "0123456789 -")
                             .trim()
                             .substring(0, kMaxUntrustedNameLength);
        if (const auto colour = so->getProperty("colour"); !untrusted && isFiniteNumber(colour))
            if (const double argb = (double)colour; argb >= 0.0 && argb <= 4294967295.0)
                shape.colour = (juce::uint32)(juce::int64)argb;
        if (const auto slot = so->getProperty("colourIndex"); !untrusted && isFiniteNumber(slot))
            if (const double v = (double)slot; v >= 0.0 && v < (double)kMaxShapes)
                shape.colourIndex = (int)v;
        const juce::var curve = so->getProperty("curve");
        shape.curve = hasReadableCurve(curve)
                          ? LfoCustomWave::fromVar(curve, untrusted ? LfoCustomWave::kMaxUntrustedPoints
                                                                    : LfoCustomWave::kMaxPoints)
                          : unreadableCurve;
        const juce::var pos = so->getProperty("position");
        if (pos.isArray())
            for (const auto& c : *pos.getArray()) {
                if ((int)shape.position.size() >= maxPosition)
                    break;
                shape.position.push_back(isFiniteNumber(c) ? (float)(double)c : 0.5f);
            }
        out.push_back(std::move(shape));
        if ((int)out.size() >= maxShapes)
            break;
    }
    return out;
}

void sanitiseShapes(std::vector<Shape>& shapes) {
    if ((int)shapes.size() > kMaxShapes)
        shapes.resize((size_t)kMaxShapes);
    for (auto& shape : shapes) {
        shape.name = shape.name.trim().substring(0, kMaxNameLength);
        shape.curve.sanitise();
        while ((int)shape.position.size() < kMapDimensions)
            shape.position.push_back(0.5f);
        for (auto& c : shape.position)
            c = std::isfinite(c) ? juce::jlimit(0.0f, 1.0f, c) : 0.5f;
    }
    if (std::any_of(shapes.begin(), shapes.end(), [](const Shape& s) { return s.colourIndex >= 0; }))
        assignColourSlots(shapes);
}

} // namespace synth::morph
