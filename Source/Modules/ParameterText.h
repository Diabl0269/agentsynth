// Concern: how a percent, a time, a decibel level, a pan position, a ratio and a phase angle read as text -- on a
// knob's value box and to a screen reader -- and how typed text reads back; and how a frequency knob's travel maps to
// hertz.
#pragma once

#include <cmath>
#include <juce_audio_processors/juce_audio_processors.h>

namespace synth {

/** "440 Hz", "55.5 Hz", "0.25 Hz", "1.2 kHz", "12.5 kHz"; a negative shift keeps its sign ("-440 Hz"). */
inline juce::String frequencyToText(float hz) {
    const juce::String sign = hz < 0.0f ? "-" : "";
    const float a = std::abs(hz);
    if (a >= 1000.0f)
        return sign + juce::String(a / 1000.0f, 1) + " kHz";
    if (a >= 100.0f)
        return sign + juce::String(juce::roundToInt(a)) + " Hz";
    return sign + juce::String(a, a < 10.0f ? 2 : 1) + " Hz";
}

/** Reads "1.2 kHz", "1.2k", "440 Hz" and a bare "440" back as hertz. */
inline float frequencyFromText(const juce::String& text) {
    const auto trimmed = text.trim();
    const float number = trimmed.getFloatValue();
    return trimmed.containsChar('k') || trimmed.containsChar('K') ? number * 1000.0f : number;
}

/** Parameter attributes that format and parse a frequency in hertz. */
inline juce::AudioParameterFloatAttributes frequencyAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float v, int) { return frequencyToText(v); })
        .withValueFromStringFunction([](const juce::String& t) { return frequencyFromText(t); });
}

/** "50 %". */
inline juce::String percentToText(float v) { return juce::String(juce::roundToInt(v)) + " %"; }

/** Reads "50 %", "50%" and a bare "50" back as a percent. */
inline float percentFromText(const juce::String& text) {
    return text.trim().upToFirstOccurrenceOf("%", false, false).getFloatValue();
}

/** Below 10 ms with one decimal ("7.5 ms"), then whole milliseconds ("120 ms"), then seconds ("1.50 s"). */
inline juce::String millisecondsToText(float ms) {
    if (ms < 10.0f)
        return juce::String(ms, 1) + " ms";
    // juce::String(value, 0) does not round, so the whole number is made here.
    const int whole = juce::roundToInt(ms);
    if (whole >= 1000)
        return juce::String(ms / 1000.0f, 2) + " s";
    return juce::String(whole) + " ms";
}

/** Reads "120 ms", "1.5 s" and a bare "120" (milliseconds) back as milliseconds. */
inline float millisecondsFromText(const juce::String& text) {
    const auto t = text.trim();
    if (t.endsWithIgnoreCase("ms"))
        return t.dropLastCharacters(2).getFloatValue();
    if (t.endsWithIgnoreCase("s"))
        return t.dropLastCharacters(1).getFloatValue() * 1000.0f;
    return t.getFloatValue();
}

/** "90°". */
inline juce::String degreesToText(float v) {
    return juce::String(juce::roundToInt(v)) + juce::String(juce::CharPointer_UTF8("\xc2\xb0"));
}

/** Reads "90°", "90 deg" and a bare "90" back as degrees. */
inline float degreesFromText(const juce::String& text) { return text.trim().getFloatValue(); }

/** Parameter attributes that format and parse a percent, keeping the host-facing unit label. */
inline juce::AudioParameterFloatAttributes percentAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withLabel("%")
        .withStringFromValueFunction([](float v, int) { return percentToText(v); })
        .withValueFromStringFunction([](const juce::String& t) { return percentFromText(t); });
}

/** A stored 0..1 amount as a percent: 0.25 reads "25 %". */
inline juce::String fractionToText(float v) { return percentToText(v * 100.0f); }

/** Reads "25 %", "25%" and a bare "25" back as the 0..1 amount 0.25. */
inline float fractionFromText(const juce::String& text) { return percentFromText(text) / 100.0f; }

/** Parameter attributes for a plain 0..1 amount (Blend, Mix, Level, Depth, ...): the value is stored, automated
    and patched as 0..1 and shown as 0-100 %. */
inline juce::AudioParameterFloatAttributes fractionPercentAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withLabel("%")
        .withStringFromValueFunction([](float v, int) { return fractionToText(v); })
        .withValueFromStringFunction([](const juce::String& t) { return fractionFromText(t); });
}

/** A new linear-range float parameter with the given display attributes; the caller hands it to addParameter. */
inline juce::AudioParameterFloat* newRangedParameter(const char* id, const char* name, float lo, float hi, float def,
                                                     const juce::AudioParameterFloatAttributes& attributes) {
    return new juce::AudioParameterFloat(id, name, juce::NormalisableRange<float>(lo, hi), def, attributes);
}

/** A new plain 0..1 amount parameter shown as a percent; the caller hands it to addParameter, which owns it. */
inline juce::AudioParameterFloat* newFractionParameter(const char* id, const char* name, float defaultValue) {
    return new juce::AudioParameterFloat(id, name, juce::NormalisableRange<float>(0.0f, 1.0f), defaultValue,
                                         fractionPercentAttributes());
}

/** Parameter attributes that format and parse a time held in milliseconds. */
inline juce::AudioParameterFloatAttributes millisecondsAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withLabel("ms")
        .withStringFromValueFunction([](float v, int) { return millisecondsToText(v); })
        .withValueFromStringFunction([](const juce::String& t) { return millisecondsFromText(t); });
}

/** Parameter attributes that format and parse a time held in seconds: 0.3 reads "300 ms", 3.0 reads "3.00 s". */
inline juce::AudioParameterFloatAttributes secondsAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withLabel("s")
        .withStringFromValueFunction([](float v, int) { return millisecondsToText(v * 1000.0f); })
        .withValueFromStringFunction([](const juce::String& t) { return millisecondsFromText(t) / 1000.0f; });
}

/** Parameter attributes that format and parse an angle in degrees. */
inline juce::AudioParameterFloatAttributes degreesAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withLabel("deg")
        .withStringFromValueFunction([](float v, int) { return degreesToText(v); })
        .withValueFromStringFunction([](const juce::String& t) { return degreesFromText(t); });
}

/** "0.0 st", "-12.0 st": one decimal, and a value that rounds to zero never prints as "-0.0". */
inline juce::String semitonesToText(float v) {
    const float r = std::round(v * 10.0f) / 10.0f;
    return juce::String(r == 0.0f ? 0.0f : r, 1) + " st";
}

/** Reads "-12.0 st", "-12st" and a bare "-12" back as semitones. */
inline float semitonesFromText(const juce::String& text) {
    return text.trim().upToFirstOccurrenceOf("st", false, true).getFloatValue();
}

/** Parameter attributes that format and parse a pitch shift in semitones. */
inline juce::AudioParameterFloatAttributes semitonesAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withLabel("st")
        .withStringFromValueFunction([](float v, int) { return semitonesToText(v); })
        .withValueFromStringFunction([](const juce::String& t) { return semitonesFromText(t); });
}

/** "0.0 ct", "12.5 ct": one decimal, so a skewed knob's fine low range still reads exactly. */
inline juce::String centsToText(float v) {
    const float r = std::round(v * 10.0f) / 10.0f;
    return juce::String(r == 0.0f ? 0.0f : r, 1) + " ct";
}

/** Reads "12.5 ct", "12ct" and a bare "12" back as cents. */
inline float centsFromText(const juce::String& text) {
    return text.trim().upToFirstOccurrenceOf("ct", false, true).getFloatValue();
}

/** Parameter attributes that format and parse a detune in cents. */
inline juce::AudioParameterFloatAttributes centsAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withLabel("ct")
        .withStringFromValueFunction([](float v, int) { return centsToText(v); })
        .withValueFromStringFunction([](const juce::String& t) { return centsFromText(t); });
}

/** A 0..N multiplier shown as a percent: 1.0 reads "100%", 0.5 reads "50%". */
inline juce::AudioParameterFloatAttributes multiplierPercentAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withLabel("%")
        .withStringFromValueFunction([](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; })
        .withValueFromStringFunction([](const juce::String& t) { return percentFromText(t) / 100.0f; });
}

/** "-6.0 dB", "0.0 dB": one decimal by default, and a value that rounds to zero never prints as "-0.0". */
inline juce::String decibelsToText(float v, int decimals = 1) {
    const float scale = std::pow(10.0f, (float)decimals);
    const float r = std::round(v * scale) / scale;
    return juce::String(r == 0.0f ? 0.0f : r, decimals) + " dB";
}

/** Reads "-6.0 dB", "-6dB" and a bare "-6" back as decibels. */
inline float decibelsFromText(const juce::String& text) {
    return text.trim().upToFirstOccurrenceOf("dB", false, true).getFloatValue();
}

/** Parameter attributes that format and parse a level or gain in decibels. */
inline juce::AudioParameterFloatAttributes decibelsAttributes(int decimals = 1) {
    return juce::AudioParameterFloatAttributes()
        .withLabel("dB")
        .withStringFromValueFunction([decimals](float v, int) { return decibelsToText(v, decimals); })
        .withValueFromStringFunction([](const juce::String& t) { return decibelsFromText(t); });
}

/** A pan position in -1..1 as "L 40", "C" or "R 25" (0-100 either side). */
inline juce::String panToText(float v) {
    const int amount = juce::roundToInt(std::abs(v) * 100.0f);
    if (amount == 0)
        return "C";
    return (v < 0.0f ? "L " : "R ") + juce::String(amount);
}

/** Reads "L 40", "l40", "R 25", "C" and a bare -1..1 number ("-0.4") back as a pan position. */
inline float panFromText(const juce::String& text) {
    const auto t = text.trim();
    if (t.isEmpty() || t.startsWithIgnoreCase("c"))
        return 0.0f;
    if (t.startsWithIgnoreCase("l"))
        return -t.substring(1).getFloatValue() / 100.0f;
    if (t.startsWithIgnoreCase("r"))
        return t.substring(1).getFloatValue() / 100.0f;
    return t.getFloatValue();
}

/** Parameter attributes that format and parse a pan position held in -1..1. */
inline juce::AudioParameterFloatAttributes panAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float v, int) { return panToText(v); })
        .withValueFromStringFunction([](const juce::String& t) { return panFromText(t); });
}

/** "4.0:1", "20.0:1". */
inline juce::String ratioToText(float v) { return juce::String(v, 1) + ":1"; }

/** Reads "4.0:1", "4:1" and a bare "4" back as the first term of a ratio. */
inline float ratioFromText(const juce::String& text) {
    return text.trim().upToFirstOccurrenceOf(":", false, false).getFloatValue();
}

/** Parameter attributes that format and parse a ratio such as a compression ratio. */
inline juce::AudioParameterFloatAttributes ratioAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float v, int) { return ratioToText(v); })
        .withValueFromStringFunction([](const juce::String& t) { return ratioFromText(t); });
}

/** A value that runs lo..hi, shown as 0-100 % of that travel (a drive of 1..20 reads "0 %" to "100 %"). */
inline juce::AudioParameterFloatAttributes rangePercentAttributes(float lo, float hi) {
    return juce::AudioParameterFloatAttributes()
        .withLabel("%")
        .withStringFromValueFunction([lo, hi](float v, int) { return percentToText((v - lo) / (hi - lo) * 100.0f); })
        .withValueFromStringFunction(
            [lo, hi](const juce::String& t) { return lo + percentFromText(t) / 100.0f * (hi - lo); });
}

/** A whole-number pitch step with its unit: "-12 st", "2 oct". */
inline juce::AudioParameterIntAttributes semitoneStepAttributes() {
    return juce::AudioParameterIntAttributes()
        .withLabel("st")
        .withStringFromValueFunction([](int v, int) { return juce::String(v) + " st"; })
        .withValueFromStringFunction(
            [](const juce::String& t) { return t.trim().upToFirstOccurrenceOf("st", false, true).getIntValue(); });
}

inline juce::AudioParameterIntAttributes octaveStepAttributes() {
    return juce::AudioParameterIntAttributes()
        .withLabel("oct")
        .withStringFromValueFunction([](int v, int) { return juce::String(v) + " oct"; })
        .withValueFromStringFunction(
            [](const juce::String& t) { return t.trim().upToFirstOccurrenceOf("oct", false, true).getIntValue(); });
}

/** A whole-number frequency ratio: "2:1". */
inline juce::AudioParameterIntAttributes ratioStepAttributes() {
    return juce::AudioParameterIntAttributes()
        .withLabel(":1")
        .withStringFromValueFunction([](int v, int) { return juce::String(v) + ":1"; })
        .withValueFromStringFunction([](const juce::String& t) { return (int)ratioFromText(t); });
}

/** A bit depth: "16 bit". */
inline juce::AudioParameterFloatAttributes bitsAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float v, int) { return juce::String(juce::roundToInt(v)) + " bit"; })
        .withValueFromStringFunction([](const juce::String& t) { return t.trim().getFloatValue(); });
}

/** A tempo: "120"; the BPM caption beside the readout is its unit (the value box has no room for it). */
inline juce::AudioParameterFloatAttributes bpmAttributes() {
    return juce::AudioParameterFloatAttributes()
        .withLabel("BPM")
        .withStringFromValueFunction([](float v, int) { return juce::String(juce::roundToInt(v)); })
        .withValueFromStringFunction([](const juce::String& t) { return t.trim().getFloatValue(); });
}

/** A range where each equal step of knob travel covers the same number of octaves. `start` must be above 0.
 *  Values snap to `interval` hertz and the two ends are exact. Read a parameter's position only through the
 *  range: code that copies its start, end and skew into a plain range loses this curve. */
inline juce::NormalisableRange<float> logFrequencyRange(float start, float end, float interval = 0.01f) {
    juce::NormalisableRange<float> range(
        start, end,
        [](float lo, float hi, float position) {
            if (position <= 0.0f)
                return lo;
            return position >= 1.0f ? hi : lo * std::pow(hi / lo, position);
        },
        [](float lo, float hi, float hz) { return std::log(juce::jlimit(lo, hi, hz) / lo) / std::log(hi / lo); },
        [start, end, interval](float, float, float hz) {
            return juce::jlimit(start, end, start + interval * std::round((hz - start) / interval));
        });
    range.interval = interval;
    return range;
}

} // namespace synth
