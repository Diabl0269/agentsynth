#include "Transport/TransportDoc.h"
#include "Music/SongKey.h"
#include "Transport/TempoMap.h"
#include "Transport/TransportService.h"
#include <cmath>

namespace synth {

namespace {
constexpr const char* kBpm = "bpm";
constexpr const char* kTimeSigNum = "timeSigNum";
constexpr const char* kTimeSigDen = "timeSigDen";
constexpr const char* kLoopStart = "loopStartBeat";
constexpr const char* kLoopEnd = "loopEndBeat";
constexpr const char* kLoopEnabled = "loopEnabled";
constexpr const char* kPunchStart = "punchStartBeat";
constexpr const char* kPunchEnd = "punchEndBeat";
constexpr const char* kPunchEnabled = "punchEnabled";
constexpr const char* kSongKey = "songKey";
constexpr const char* kChanges = "tempoChanges";
constexpr const char* kBar = "bar";
constexpr const char* kRamp = "ramp";
constexpr const char* kOffset = "offsetBeats";

bool readNumber(const juce::DynamicObject& obj, const char* key, double& out) {
    const auto v = obj.getProperty(key);
    if (!(v.isDouble() || v.isInt() || v.isInt64()))
        return false;
    out = static_cast<double>(v);
    return std::isfinite(out);
}

bool readInt(const juce::DynamicObject& obj, const char* key, int& out) {
    double d = 0.0;
    if (!readNumber(obj, key, d) || d != std::floor(d) || d < 0.0 || d > 1.0e6)
        return false;
    out = static_cast<int>(d);
    return true;
}

bool isNoteValueDenominator(int d) { return d == 1 || d == 2 || d == 4 || d == 8 || d == 16 || d == 32; }

juce::var changesToVar(const TempoChangeList& changes) {
    juce::Array<juce::var> out;
    for (int i = 0; i < changes.count; ++i) {
        const auto& change = changes.items[(std::size_t)i];
        auto* item = new juce::DynamicObject();
        item->setProperty(kBar, change.bar);
        if (change.bpm > 0.0)
            item->setProperty(kBpm, change.bpm);
        if (change.numerator > 0) {
            item->setProperty(kTimeSigNum, change.numerator);
            item->setProperty(kTimeSigDen, change.denominator);
        }
        if (change.ramp)
            item->setProperty(kRamp, true);
        // Written only off the bar line, so a song without such a change saves byte-for-byte as before.
        if (!change.position().onBarLine())
            item->setProperty(kOffset, change.position().offsetBeats());
        out.add(juce::var(item));
    }
    return out;
}

// Optional and added later: absent is no changes, and anything malformed drops the whole list rather than
// rejecting the tempo and loop it was saved with.
TempoChangeList changesFromVar(const juce::var& v) {
    TempoChangeList out;
    const auto* items = v.getArray();
    if (items == nullptr || items->size() > kMaxTempoChanges)
        return out;
    for (const auto& entry : *items) {
        auto* obj = entry.getDynamicObject();
        TempoChange change;
        if (obj == nullptr || !readInt(*obj, kBar, change.bar))
            return {};
        if (obj->hasProperty(kBpm) && !readNumber(*obj, kBpm, change.bpm))
            return {};
        if ((obj->hasProperty(kTimeSigNum) || obj->hasProperty(kTimeSigDen)) &&
            (!readInt(*obj, kTimeSigNum, change.numerator) || !readInt(*obj, kTimeSigDen, change.denominator)))
            return {};
        if (obj->hasProperty(kRamp)) {
            const auto ramp = obj->getProperty(kRamp);
            if (!ramp.isBool())
                return {};
            change.ramp = static_cast<bool>(ramp);
        }
        if (obj->hasProperty(kOffset) && !readNumber(*obj, kOffset, change.offset))
            return {};
        out.items[(std::size_t)out.count++] = change;
    }
    if (!isValidTempoChangeList(out))
        return {};
    out.quantise(); // a tick is rarely exact in decimal text
    return out;
}
} // namespace

// Not a number and anything negative read as the bar line; a stray tick cannot make a second position.
TempoPosition::TempoPosition(int barToUse, double offsetBeats) noexcept
    : bar(barToUse)
    , tick(offsetBeats > 0.0 ? (int)std::lround(std::min(offsetBeats, kMaxTempoOffsetBeats) * kTempoTicksPerBeat) : 0) {
}

const TempoChange* TempoChangeList::at(TempoPosition position) const noexcept {
    for (int i = 0; i < count; ++i)
        if (items[(std::size_t)i].position() == position)
            return &items[(std::size_t)i];
    return nullptr;
}

void TempoChangeList::remove(TempoPosition position) noexcept {
    int out = 0;
    for (int i = 0; i < count; ++i)
        if (items[(std::size_t)i].position() != position)
            items[(std::size_t)out++] = items[(std::size_t)i];
    count = out;
}

bool TempoChangeList::put(const TempoChange& change) noexcept {
    const auto position = change.position();
    remove(position);
    if (count >= kMaxTempoChanges)
        return false;
    int at = count;
    while (at > 0 && position < items[(std::size_t)at - 1].position()) {
        items[(std::size_t)at] = items[(std::size_t)at - 1];
        --at;
    }
    items[(std::size_t)at] = change;
    items[(std::size_t)at].offset = position.offsetBeats();
    ++count;
    return true;
}

void TempoChangeList::quantise() noexcept {
    for (int i = 0; i < count; ++i)
        items[(std::size_t)i].offset = items[(std::size_t)i].position().offsetBeats();
}

bool isValidTempoChangeList(const TempoChangeList& changes) noexcept {
    if (changes.count < 0 || changes.count > kMaxTempoChanges)
        return false;
    TempoPosition previous;
    for (int i = 0; i < changes.count; ++i) {
        const auto& c = changes.items[(std::size_t)i];
        if (c.bar < 0 || c.bar > kMaxTempoChangeBar || !(c.offset >= 0.0 && c.offset < kMaxTempoOffsetBeats))
            return false;
        const auto position = c.position();
        if (!(previous < position))
            return false;
        previous = position;
        const bool tempo = c.bpm != 0.0;
        const bool meter = c.numerator != 0 || c.denominator != 0;
        if (tempo && !(c.bpm >= TransportService::kMinBpm && c.bpm <= TransportService::kMaxBpm))
            return false;
        if (meter && (c.numerator < 1 || c.numerator > 64 || !isNoteValueDenominator(c.denominator)))
            return false;
        if (meter && !position.onBarLine())
            return false;
        if (!tempo && !meter)
            return false;
        if (c.ramp && !tempo)
            return false;
    }
    return true;
}

juce::var TransportDoc::toVar() const {
    auto* obj = new juce::DynamicObject();
    obj->setProperty(kBpm, bpm);
    obj->setProperty(kTimeSigNum, timeSigNumerator);
    obj->setProperty(kTimeSigDen, timeSigDenominator);
    obj->setProperty(kLoopStart, loopStartBeat);
    obj->setProperty(kLoopEnd, loopEndBeat);
    obj->setProperty(kLoopEnabled, loopEnabled);
    // Written only when a range exists, so a project that never punched saves byte-for-byte as before.
    if (hasPunchRange()) {
        obj->setProperty(kPunchStart, punchStartBeat);
        obj->setProperty(kPunchEnd, punchEndBeat);
        obj->setProperty(kPunchEnabled, punchEnabled);
    }
    if (songKey.has_value())
        obj->setProperty(kSongKey, keyToVar(*songKey));
    if (changes.count > 0)
        obj->setProperty(kChanges, changesToVar(changes));
    return juce::var(obj);
}

// Strict on purpose: the same range rules TransportService's setters enforce, so a loaded document can
// never ask the transport for something its own API would refuse.
bool TransportDoc::fromVar(const juce::var& v) {
    auto* obj = v.getDynamicObject();
    if (obj == nullptr)
        return false;

    TransportDoc local;
    if (!readNumber(*obj, kBpm, local.bpm) || !readInt(*obj, kTimeSigNum, local.timeSigNumerator) ||
        !readInt(*obj, kTimeSigDen, local.timeSigDenominator) || !readNumber(*obj, kLoopStart, local.loopStartBeat) ||
        !readNumber(*obj, kLoopEnd, local.loopEndBeat))
        return false;

    const auto enabled = obj->getProperty(kLoopEnabled);
    if (!enabled.isBool())
        return false;
    local.loopEnabled = static_cast<bool>(enabled);

    if (local.bpm < TransportService::kMinBpm || local.bpm > TransportService::kMaxBpm)
        return false;
    if (local.timeSigNumerator < 1 || local.timeSigNumerator > 64 || !isNoteValueDenominator(local.timeSigDenominator))
        return false;
    if (local.loopStartBeat < 0.0 || local.loopEndBeat < 0.0)
        return false;
    if (local.loopEnabled && local.loopEndBeat - local.loopStartBeat < TransportService::kMinLoopLengthBeats)
        return false;

    // The song key is optional and added later: absent (every older project) is No key, and a malformed one is
    // dropped to No key rather than rejecting the tempo and loop it was saved with.
    local.songKey = keyFromVar(obj->getProperty(kSongKey));
    // The punch range is optional and added later too: absent is none, and a malformed one is dropped alone.
    double punchStart = 0.0, punchEnd = 0.0;
    const auto punchOn = obj->getProperty(kPunchEnabled);
    if (readNumber(*obj, kPunchStart, punchStart) && readNumber(*obj, kPunchEnd, punchEnd) && punchOn.isBool() &&
        punchStart >= 0.0 && punchEnd - punchStart >= kMinPunchLengthBeats) {
        local.punchStartBeat = punchStart;
        local.punchEndBeat = punchEnd;
        local.punchEnabled = static_cast<bool>(punchOn);
    }
    local.changes = changesFromVar(obj->getProperty(kChanges));

    *this = local;
    return true;
}

bool TransportDoc::operator==(const TransportDoc& o) const noexcept {
    return bpm == o.bpm && timeSigNumerator == o.timeSigNumerator && timeSigDenominator == o.timeSigDenominator &&
           loopStartBeat == o.loopStartBeat && loopEndBeat == o.loopEndBeat && loopEnabled == o.loopEnabled &&
           punchStartBeat == o.punchStartBeat && punchEndBeat == o.punchEndBeat && punchEnabled == o.punchEnabled &&
           sameKey(songKey, o.songKey) && changes == o.changes;
}

bool tempoMapVaries(const TempoMapData& map) noexcept { return map.hasTempoChanges(); }

double secondsBetweenBeats(const TempoMapData& map, double fromBeat, double toBeat) noexcept {
    return map.secondsFromBeat(toBeat) - map.secondsFromBeat(fromBeat);
}

} // namespace synth
