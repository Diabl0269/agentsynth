#include "NoteGlide.h"

namespace synth::ui::pianoroll {

namespace {
KeyedPointTween::Key keyOf(synth::NoteId id) { return static_cast<KeyedPointTween::Key>(id.value); }
bool same(double a, double b) { return std::abs(a - b) < 1.0e-9; }
} // namespace

// A note that is new to the clip appears where it rests; one that is gone has no glide left to run. Retargeting from
// drawnAt() continues smoothly when a second edit or an undo arrives mid-glide.
void NoteGlide::sync(const std::vector<synth::MidiNote>& notes, bool restored) {
    const bool glide = restored || armed_; // armed across the whole edit: only disarm() ends it
    std::map<synth::NoteId, Rest> next;
    for (const auto& note : notes) {
        next[note.id] = {note.startBeat, note.lengthBeats, note.pitch};
        const auto old = resting_.find(note.id);
        if (old == resting_.end())
            continue;
        const auto& was = old->second;
        if (same(was.start, note.startBeat) && same(was.length, note.lengthBeats) && was.pitch == note.pitch)
            continue; // unchanged: keeps any glide it is in
        const auto key = keyOf(note.id);
        if (!glide) {
            place_.erase(key); // a live edit follows the pointer
            pitch_.erase(key);
            continue;
        }
        const juce::Point<float> placeTo{(float)note.startBeat, (float)note.lengthBeats};
        const juce::Point<float> pitchTo{(float)note.pitch, 0.0f};
        place_.retarget(key, place_.drawnAt(key, {(float)was.start, (float)was.length}), placeTo);
        pitch_.retarget(key, pitch_.drawnAt(key, {(float)was.pitch, 0.0f}), pitchTo);
    }
    for (const auto& [id, rest] : resting_)
        if (next.count(id) == 0) {
            place_.erase(keyOf(id));
            pitch_.erase(keyOf(id));
        }
    resting_ = std::move(next);
    presence_.sync(notes, restored);
}

NoteGlide::Offset NoteGlide::offsetFor(synth::NoteId id) const {
    const auto key = keyOf(id);
    const auto place = place_.offsetFor(key);
    return {place.x, place.y, pitch_.offsetFor(key).x};
}

} // namespace synth::ui::pianoroll
