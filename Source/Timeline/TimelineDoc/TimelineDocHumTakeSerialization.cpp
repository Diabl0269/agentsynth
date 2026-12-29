// TimelineDocHumTakeSerialization.cpp -- Clip::humTake: its setter and its saved form, an optional "humTake" object on
// a MIDI clip. A project saved before it existed loads with none.
#include "TimelineDocInternal.h"

#include "Music/SongKey.h"
#include "Timeline/Melody/HumTake.h"

namespace synth {
namespace detail {
namespace {

constexpr double kMaxTakeSeconds = 1.0e6;
constexpr double kMinSecondsPerBeat = 1.0e-3, kMaxSecondsPerBeat = 100.0;
constexpr double kMaxTakeBeats = 1.0e9;
constexpr double kMinGridBeats = 1.0 / 256.0, kMaxGridBeats = 64.0;

bool isNumber(const juce::var& v) { return v.isDouble() || v.isInt() || v.isInt64(); }

// NaN fails every comparison, so these reject it too.
bool within(double v, double lo, double hi) { return v >= lo && v <= hi; }

bool readNumber(const juce::DynamicObject& obj, const char* key, double& out) {
    const juce::var v = obj.getProperty(key);
    if (!isNumber(v))
        return false;
    out = static_cast<double>(v);
    return true;
}

bool readBool(const juce::DynamicObject& obj, const char* key, bool& out) {
    const juce::var v = obj.getProperty(key);
    if (!v.isBool())
        return false;
    out = static_cast<bool>(v);
    return true;
}

// A note is [startSec, endSec, midi, rmsDb].
bool readNote(const juce::var& v, melody::CutNote& note) {
    const auto* a = v.getArray();
    if (a == nullptr || a->size() != 4)
        return false;
    for (const auto& item : *a)
        if (!isNumber(item))
            return false;
    note = {static_cast<double>(a->getReference(0)), static_cast<double>(a->getReference(1)),
            static_cast<float>(static_cast<double>(a->getReference(2))),
            static_cast<float>(static_cast<double>(a->getReference(3)))};
    return true;
}

// [[startSec, endSec], ...]
bool readHeard(const juce::var& v, std::vector<std::pair<double, double>>& out) {
    const auto* spans = v.getArray();
    if (spans == nullptr || spans->size() > TimelineDoc::kMaxNotesPerClip)
        return false;
    for (const auto& item : *spans) {
        const auto* a = item.getArray();
        if (a == nullptr || a->size() != 2 || !isNumber(a->getReference(0)) || !isNumber(a->getReference(1)))
            return false;
        out.emplace_back(static_cast<double>(a->getReference(0)), static_cast<double>(a->getReference(1)));
    }
    return true;
}

bool readSettings(const juce::var& v, melody::TakeFixSettings& out) {
    const auto* o = v.getDynamicObject();
    if (o == nullptr || !readBool(*o, "tuning", out.correctTuning) || !readBool(*o, "cleanUp", out.cleanUp) ||
        !readBool(*o, "octaves", out.fixOctaves) || !readNumber(*o, "gridBeats", out.gridBeats) ||
        !readNumber(*o, "gridAmount", out.gridAmount))
        return false;
    if (!o->hasProperty("key"))
        return true;
    out.key = keyFromVar(o->getProperty("key"));
    return out.key.has_value();
}

juce::var settingsVar(const melody::TakeFixSettings& settings) {
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty("tuning", settings.correctTuning);
    o->setProperty("cleanUp", settings.cleanUp);
    o->setProperty("octaves", settings.fixOctaves);
    o->setProperty("gridBeats", settings.gridBeats);
    o->setProperty("gridAmount", settings.gridAmount);
    if (settings.key.has_value())
        o->setProperty("key", keyToVar(*settings.key));
    return juce::var(o.get());
}

} // namespace

bool isValidHumTake(const melody::HumTake& take) {
    const auto validNote = [](const melody::CutNote& n) {
        return within(n.startSec, 0.0, kMaxTakeSeconds) && within(n.endSec, n.startSec, kMaxTakeSeconds) &&
               n.endSec > n.startSec && within(n.midi, 0.0, 127.0) && within(n.rmsDb, -400.0, 100.0);
    };
    const auto validSpan = [](const std::pair<double, double>& span) {
        return within(span.first, 0.0, kMaxTakeSeconds) && within(span.second, span.first, kMaxTakeSeconds) &&
               span.second > span.first;
    };
    if (!take.heard.empty() &&
        (take.heard.size() != take.notes.size() || !std::all_of(take.heard.begin(), take.heard.end(), validSpan)))
        return false;
    const auto& s = take.settings;
    return !take.notes.empty() && take.notes.size() <= (size_t)TimelineDoc::kMaxNotesPerClip &&
           within(take.secondsPerBeat, kMinSecondsPerBeat, kMaxSecondsPerBeat) && take.lengthBeats > 0.0 &&
           within(take.lengthBeats, 0.0, kMaxTakeBeats) && within(s.gridBeats, kMinGridBeats, kMaxGridBeats) &&
           within(s.gridAmount, 0.0, 1.0) && (!s.key.has_value() || (s.key->mask & 0xFFF) != 0) &&
           std::all_of(take.notes.begin(), take.notes.end(), validNote);
}

void writeClipHumTake(juce::DynamicObject& obj, const Clip& clip) {
    if (clip.humTake == nullptr || !isValidHumTake(*clip.humTake))
        return;
    juce::Array<juce::var> notes;
    for (const auto& n : clip.humTake->notes)
        notes.add(juce::Array<juce::var>{n.startSec, n.endSec, (double)n.midi, (double)n.rmsDb});
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty("secondsPerBeat", clip.humTake->secondsPerBeat);
    o->setProperty("lengthBeats", clip.humTake->lengthBeats);
    o->setProperty("settings", settingsVar(clip.humTake->settings));
    o->setProperty("notes", notes);
    if (!clip.humTake->heard.empty()) {
        juce::Array<juce::var> heard;
        for (const auto& [start, end] : clip.humTake->heard)
            heard.add(juce::Array<juce::var>{start, end});
        o->setProperty("heard", heard);
    }
    obj.setProperty("humTake", juce::var(o.get()));
}

// The take only serves a later fix, so anything unreadable loads as none, never a failed load.
void readClipHumTake(const juce::DynamicObject& obj, Clip& clip) {
    clip.humTake.reset();
    const auto* o = obj.getProperty("humTake").getDynamicObject();
    if (o == nullptr || clip.assetRef.isNotEmpty())
        return;
    melody::HumTake take;
    const auto* notes = o->getProperty("notes").getArray();
    if (notes == nullptr || notes->size() > TimelineDoc::kMaxNotesPerClip ||
        !readNumber(*o, "secondsPerBeat", take.secondsPerBeat) || !readNumber(*o, "lengthBeats", take.lengthBeats) ||
        !readSettings(o->getProperty("settings"), take.settings))
        return;
    for (const auto& item : *notes) {
        melody::CutNote note{};
        if (!readNote(item, note))
            return;
        take.notes.push_back(note);
    }
    if (o->hasProperty("heard") && !readHeard(o->getProperty("heard"), take.heard))
        return;
    if (isValidHumTake(take))
        clip.humTake = std::make_shared<const melody::HumTake>(std::move(take));
}

} // namespace detail

bool TimelineDoc::setClipHumTake(ClipId id, std::shared_ptr<const melody::HumTake> take) {
    if (take != nullptr && !detail::isValidHumTake(*take))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr || (take != nullptr && clip->assetRef.isNotEmpty()))
        return false;
    if (melody::sameTake(clip->humTake, take))
        return true;
    return applyMutation([&] {
        clip->humTake = std::move(take);
        syncLinkedClips(*clip);
        return true;
    });
}

} // namespace synth
