#include "AI/KnowledgeProjectDoc.h"

namespace synth {

namespace {
constexpr int kMaxSongNotes = 64; // a hand-edited file cannot grow the list without end
}

juce::var KnowledgeProjectDoc::toVar() const {
    juce::Array<juce::var> list;
    for (const auto& note : notes)
        list.add(knowledge::noteToVar(note));
    auto* obj = new juce::DynamicObject();
    obj->setProperty("songOn", songOn);
    obj->setProperty("notes", list);
    return juce::var(obj);
}

bool KnowledgeProjectDoc::fromVar(const juce::var& v) {
    if (!v.isObject())
        return false;
    KnowledgeProjectDoc local;
    local.songOn = !v.hasProperty("songOn") || static_cast<bool>(v.getProperty("songOn", true));
    if (const auto* list = v.getProperty("notes", {}).getArray()) {
        for (const auto& item : *list) {
            knowledge::Note note;
            if (knowledge::noteFromVar(item, knowledge::Reach::ThisSong, note) &&
                static_cast<int>(local.notes.size()) < kMaxSongNotes)
                local.notes.push_back(std::move(note));
        }
    }
    *this = std::move(local);
    return true;
}

} // namespace synth
