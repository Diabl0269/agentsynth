#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"

#include <cmath>
#include <cstdint>
#include <juce_core/juce_core.h>
#include <limits>

// The typed readers every part of the timeline's saved form shares.
namespace synth::detail {

// -- juce::var readers ---------------------------------------------------------
// Loader rule: an ABSENT property takes the field's default; a PRESENT property must be
// well-typed and in range or the whole load fails. That keeps hand-authored files ergonomic
// without ever letting malformed data through.

inline bool readInt(const juce::var& v, int& out) {
    if (v.isInt()) {
        out = static_cast<int>(v);
        return true;
    }
    if (v.isInt64()) {
        // Route through juce::int64: on LP64 Linux std::int64_t is `long`, which juce::var can
        // convert to via BOTH its int and int64 operators — a direct cast is ambiguous there.
        const auto wide = static_cast<std::int64_t>(static_cast<juce::int64>(v));
        if (wide < std::numeric_limits<int>::min() || wide > std::numeric_limits<int>::max())
            return false;
        out = static_cast<int>(wide);
        return true;
    }
    return false;
}

inline bool readInt64(const juce::var& v, std::int64_t& out) {
    if (v.isInt() || v.isInt64()) {
        out = static_cast<std::int64_t>(static_cast<juce::int64>(v));
        return true;
    }
    return false;
}

// Accepts ints too: a JSON writer is free to emit 4 rather than 4.0 for a whole-numbered beat.
inline bool readDouble(const juce::var& v, double& out) {
    if (v.isDouble() || v.isInt() || v.isInt64()) {
        out = static_cast<double>(v);
        return true;
    }
    return false;
}

inline bool readBool(const juce::var& v, bool& out) {
    if (!v.isBool())
        return false;
    out = static_cast<bool>(v);
    return true;
}

inline bool readString(const juce::var& v, juce::String& out) {
    if (!v.isString())
        return false;
    out = v.toString();
    return true;
}

inline bool readOptionalInt(const juce::var& v, int& out) { return v.isVoid() || readInt(v, out); }
inline bool readOptionalInt64(const juce::var& v, std::int64_t& out) { return v.isVoid() || readInt64(v, out); }
inline bool readOptionalDouble(const juce::var& v, double& out) { return v.isVoid() || readDouble(v, out); }
inline bool readOptionalBool(const juce::var& v, bool& out) { return v.isVoid() || readBool(v, out); }
inline bool readOptionalString(const juce::var& v, juce::String& out) { return v.isVoid() || readString(v, out); }

inline bool readOptionalFloat(const juce::var& v, float& out) {
    if (v.isVoid())
        return true;
    double asDouble = 0.0;
    if (!readDouble(v, asDouble) || !std::isfinite(asDouble))
        return false;
    out = static_cast<float>(asDouble);
    return true;
}

// A required, strictly positive id, bounded above so the next `id + 1` allocation can never
// signed-overflow.
inline bool readId(const juce::var& v, std::int64_t& out) {
    return readInt64(v, out) && out > 0 && out <= TimelineDoc::kMaxIdValue;
}

// An optional next-id counter: absent leaves the caller's default, present must be in
// [1, kMaxIdValue] for the same overflow reason as readId.
inline bool readOptionalCounter(const juce::var& v, std::int64_t& out) {
    if (v.isVoid())
        return true;
    return readInt64(v, out) && out >= 1 && out <= TimelineDoc::kMaxIdValue;
}

// A clip's optional link group: absent leaves 0 (not linked), present must be in [0, kMaxIdValue].
inline bool readOptionalLinkGroup(const juce::var& v, std::int64_t& out) {
    return v.isVoid() || (readInt64(v, out) && out >= 0 && out <= TimelineDoc::kMaxIdValue);
}

// Absent -> empty list; present must be an array.
inline bool readOptionalArray(const juce::var& v, const juce::Array<juce::var>*& out) {
    if (v.isVoid())
        return true;
    if (!v.isArray())
        return false;
    out = v.getArray();
    return out != nullptr;
}

} // namespace synth::detail
