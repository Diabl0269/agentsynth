#include "Timeline/AudioClipProcess.h"
#include <cmath>

namespace synth {

std::optional<NormalizeGain> normalizeGainFor(float peak, double targetDb) {
    if (!std::isfinite(peak) || !std::isfinite(targetDb) || !(peak > 1e-6f))
        return std::nullopt;
    const double needed = targetDb - 20.0 * std::log10((double)peak);
    const double stepped = std::round(needed * 10.0) / 10.0;
    NormalizeGain out;
    out.limited = stepped > kClipGainMaxDb;
    out.gainDb = std::min(kClipGainMaxDb, std::max(kClipGainMinDb, stepped));
    return out;
}

std::optional<double> parseNormalizeLevel(const juce::String& text) {
    const auto trimmed = text.trim();
    if (!trimmed.containsAnyOf("0123456789") || !trimmed.containsOnly("-.0123456789") ||
        trimmed.lastIndexOfChar('-') > 0 || trimmed.indexOfChar('.') != trimmed.lastIndexOfChar('.'))
        return std::nullopt;
    const double level = std::round(trimmed.getDoubleValue() * 10.0) / 10.0;
    if (level < kNormalizeMinDb || level > kNormalizeMaxDb)
        return std::nullopt;
    return level == 0.0 ? 0.0 : level; // never "-0.0"
}

juce::String normalizeLevelText(double levelDb) { return juce::String(levelDb, 1); }

double normalizeLevelFrom(const juce::String& stored) {
    return parseNormalizeLevel(stored).value_or(kNormalizeTargetDb);
}

bool applyAudioClipReverse(TimelineDoc& doc, ClipId id, const juce::String& reversedRef) {
    const auto* clip = doc.getClip(id);
    if (clip == nullptr || clip->assetRef.isEmpty() || reversedRef.isEmpty())
        return false;
    return doc.setClipAsset(id, reversedRef, 0.0);
}

} // namespace synth
