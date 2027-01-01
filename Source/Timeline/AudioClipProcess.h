#pragma once

// What Reverse and Normalize do to an audio clip's document fields (docs/timeline/clips.md#reverse-and-normalize). The
// audio itself is read and written by MainComponentClipProcess.cpp; these are the pure parts, headless-testable.

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <optional>

namespace synth {

/** The level Normalize raises a clip's loudest peak to until the user picks another, in dBFS: 1 dB of headroom, so two
 *  normalized clips that overlap in a crossfade do not clip. */
constexpr double kNormalizeTargetDb = -1.0;

/** The levels "Normalize to..." takes, and the app setting the last one is remembered under. */
constexpr double kNormalizeMinDb = -50.0;
constexpr double kNormalizeMaxDb = 0.0;
inline constexpr const char* kNormalizeLevelSettingKey = "normalizeTargetDb";

/** A typed or stored level, to 0.1 dB; nullopt when `text` is not a number from kNormalizeMinDb to kNormalizeMaxDb. */
std::optional<double> parseNormalizeLevel(const juce::String& text);
/** A level as the field, the setting and the status line write it: "-6.0". */
juce::String normalizeLevelText(double levelDb);
/** The level to normalize to for a stored setting value: kNormalizeTargetDb when it is missing or unusable. */
double normalizeLevelFrom(const juce::String& stored);

/** The range of a clip's gain (what the gain handle and keys keep to; the model itself accepts any value). */
constexpr double kClipGainMinDb = -96.0;
constexpr double kClipGainMaxDb = 36.0;

struct NormalizeGain {
    double gainDb = 0.0;
    /** True when the gain the target needs is above kClipGainMaxDb, so the peak lands below the target. */
    bool limited = false;
};

/** The clip gain that brings a window whose loudest sample is `peak` (linear, 0..) to `targetDb`, rounded to 0.1 dB
 *  (the gain handle's step) and kept to the clip gain range. nullopt for a silent or unreadable window (`peak` not
 *  above 1e-6, about -120 dBFS), where no gain makes a level. */
std::optional<NormalizeGain> normalizeGainFor(float peak, double targetDb = kNormalizeTargetDb);

/** Points audio clip `id` at `reversedRef`, the reversed copy of the window it plays, read from 0 s. Length, start,
 *  fades and gain stay as they are, so the clip looks the same and plays the same sound backwards. The clip's stretch
 *  origin is cleared with the asset change (a later stretch starts from the audio it now plays). Call inside one
 *  recorded change; false when the clip is not an audio clip or the ref is refused. */
bool applyAudioClipReverse(TimelineDoc& doc, ClipId id, const juce::String& reversedRef);

} // namespace synth
