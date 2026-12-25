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

bool applyAudioClipReverse(TimelineDoc& doc, ClipId id, const juce::String& reversedRef) {
    const auto* clip = doc.getClip(id);
    if (clip == nullptr || clip->assetRef.isEmpty() || reversedRef.isEmpty())
        return false;
    return doc.setClipAsset(id, reversedRef, 0.0);
}

} // namespace synth
