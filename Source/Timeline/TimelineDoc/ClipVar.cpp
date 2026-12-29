#include "ClipVar.h"
#include "TimelineDocInternal.h"
#include <algorithm>
#include <set>

namespace synth {

juce::var clipToVar(const Clip& clip) { return detail::writeClipVar(clip); }

std::optional<Clip> clipFromVar(const juce::var& value) {
    Clip clip;
    std::set<std::int64_t> clipIds, noteIds;
    if (!detail::readClipVar(value, clip, clipIds, noteIds))
        return std::nullopt;
    return clip;
}

void makeNotesStorable(Clip& clip) {
    auto& notes = clip.notes;
    if (notes.size() > static_cast<std::size_t>(TimelineDoc::kMaxNotesPerClip))
        notes.resize(static_cast<std::size_t>(TimelineDoc::kMaxNotesPerClip));
    std::int64_t highest = 0;
    for (const auto& note : notes)
        if (note.id.value <= TimelineDoc::kMaxIdValue / 2)
            highest = std::max(highest, note.id.value);
    std::set<std::int64_t> used;
    for (auto& note : notes)
        if (!note.id.isValid() || note.id.value > TimelineDoc::kMaxIdValue || !used.insert(note.id.value).second) {
            while (!used.insert(++highest).second) {
            }
            note.id = NoteId{highest};
        }
}

} // namespace synth
