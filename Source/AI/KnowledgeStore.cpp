#include "AI/KnowledgeStore.h"
#include "Project/SafeFileWrite.h"
#include "UserSettings.h"
#include <algorithm>
#include <iterator>
#include <set>

namespace synth {

using knowledge::Note;
using knowledge::Reach;
using knowledge::Source;
using knowledge::State;

namespace {
bool isSongNote(const Note& n) { return n.reach == Reach::ThisSong; }
} // namespace

KnowledgeStore::KnowledgeStore(juce::File globalFile)
    : globalFile_(std::move(globalFile)) {
    loadGlobal();
}

KnowledgeStore::~KnowledgeStore() = default;

// The everywhere-notes and the master switch come from `file`; this song's notes stay as they are.
void KnowledgeStore::setGlobalFile(juce::File file) {
    globalFile_ = std::move(file);
    std::vector<Note> song;
    std::copy_if(state_.notes.begin(), state_.notes.end(), std::back_inserter(song), isSongNote);
    state_.notes.clear();
    state_.masterOn = true;
    learnOn_ = true;
    loadGlobal();
    for (auto& n : song)
        state_.notes.push_back(std::move(n));
    sendSynchronousChangeMessage();
}

juce::File KnowledgeStore::defaultGlobalFile() {
    return synth::userSettingsRootDirectory().getChildFile("Knowledge").getChildFile("notes.json");
}

juce::var KnowledgeStore::tasteProfileVar() const {
    const auto lines = linesToSend();
    if (lines.isEmpty())
        return {};
    juce::Array<juce::var> out;
    for (const auto& line : lines)
        out.add(line);
    return juce::var(out);
}

const Note* KnowledgeStore::find(const juce::String& id) const {
    const int i = indexOf(id);
    return i < 0 ? nullptr : &state_.notes[static_cast<size_t>(i)];
}

int KnowledgeStore::indexOf(const juce::String& id) const {
    for (size_t i = 0; i < state_.notes.size(); ++i)
        if (state_.notes[i].id == id)
            return static_cast<int>(i);
    return -1;
}

bool KnowledgeStore::touchesSong(const State& a, const State& b) {
    if (a.songOn != b.songOn)
        return true;
    std::vector<Note> sa, sb;
    std::copy_if(a.notes.begin(), a.notes.end(), std::back_inserter(sa), isSongNote);
    std::copy_if(b.notes.begin(), b.notes.end(), std::back_inserter(sb), isSongNote);
    return sa != sb;
}

// The one place a change lands: it is saved, announced, and handed to the recorder (the app's undo step).
void KnowledgeStore::commit(const State& before) {
    if (before == state_)
        return;
    saveGlobal();
    sendSynchronousChangeMessage();
    if (recorder_)
        recorder_(before, state_, touchesSong(before, state_));
}

juce::String KnowledgeStore::addNote(const juce::String& text, Reach reach) {
    const auto clean = knowledge::cleanNoteText(text);
    if (clean.isEmpty())
        return {};
    const State before = state_;
    Note note;
    note.id = juce::Uuid().toString();
    note.text = clean;
    note.reach = reach;
    state_.notes.push_back(note);
    commit(before);
    return note.id;
}

bool KnowledgeStore::editNote(const juce::String& id, const juce::String& text, Reach reach) {
    const int i = indexOf(id);
    const auto clean = knowledge::cleanNoteText(text);
    if (i < 0 || clean.isEmpty())
        return false;
    const State before = state_;
    auto& note = state_.notes[static_cast<size_t>(i)];
    note.text = clean;
    note.reach = reach;
    note.source = Source::FromYou; // an edited note is the user's now,
    note.why.clear();              // and the reason was for the old words
    commit(before);
    return true;
}

KnowledgeStore::ImportResult KnowledgeStore::importNotes(const std::vector<Note>& notes) {
    const auto wordsKey = [](const Note& n) { return knowledge::lineForRequest(n.text).toLowerCase(); };
    std::set<juce::String> have;
    for (const auto& n : state_.notes)
        have.insert(wordsKey(n));

    ImportResult result;
    const State before = state_;
    int room = kMaxGlobalNotes - globalCount();
    for (const auto& from : notes) {
        Note note;
        note.text = knowledge::cleanNoteText(from.text);
        if (note.text.isEmpty())
            continue;
        if (have.count(wordsKey(note)) > 0) {
            ++result.alreadyHere;
            continue;
        }
        if (room <= 0) {
            ++result.noRoom;
            continue;
        }
        --room;
        have.insert(wordsKey(note));
        note.id = juce::Uuid().toString();
        note.source = Source::Imported;
        note.why = knowledge::cleanWhy(from.why);
        result.addedIds.add(note.id);
        state_.notes.push_back(std::move(note));
    }
    commit(before);
    return result;
}

bool KnowledgeStore::setNoteEnabled(const juce::String& id, bool enabled) {
    const int i = indexOf(id);
    if (i < 0)
        return false;
    const State before = state_;
    state_.notes[static_cast<size_t>(i)].enabled = enabled;
    commit(before);
    return true;
}

bool KnowledgeStore::removeNote(const juce::String& id) {
    const int i = indexOf(id);
    if (i < 0)
        return false;
    const State before = state_;
    state_.notes.erase(state_.notes.begin() + i);
    commit(before);
    return true;
}

void KnowledgeStore::setMasterOn(bool on) {
    const State before = state_;
    state_.masterOn = on;
    commit(before);
}

void KnowledgeStore::setSongOn(bool on) {
    const State before = state_;
    state_.songOn = on;
    commit(before);
}

void KnowledgeStore::setLearnFromEditsOn(bool on) {
    if (learnOn_ == on)
        return;
    learnOn_ = on;
    saveGlobal();
    sendSynchronousChangeMessage();
}

int KnowledgeStore::learnedCount() const {
    return (int)std::count_if(state_.notes.begin(), state_.notes.end(),
                              [](const Note& n) { return n.source == Source::Learned; });
}

int KnowledgeStore::globalCount() const {
    return (int)std::count_if(state_.notes.begin(), state_.notes.end(), [](const Note& n) { return !isSongNote(n); });
}

// One change that drops every note `drop` picks; the recorder sees it as one undo step.
int KnowledgeStore::removeWhere(const std::function<bool(const Note&)>& drop) {
    const State before = state_;
    const auto cut = std::remove_if(state_.notes.begin(), state_.notes.end(), drop);
    const int removed = (int)std::distance(cut, state_.notes.end());
    state_.notes.erase(cut, state_.notes.end());
    commit(before);
    return removed;
}

int KnowledgeStore::removeLearnedNotes() {
    return removeWhere([](const Note& n) { return n.source == Source::Learned; });
}

int KnowledgeStore::removeAllGlobalNotes() {
    return removeWhere([](const Note& n) { return !isSongNote(n); });
}

void KnowledgeStore::restoreState(const State& state) {
    if (state == state_)
        return;
    state_ = state;
    saveGlobal();
    const juce::ScopedValueSetter<bool> restoring(restoring_, true);
    sendSynchronousChangeMessage();
}

KnowledgeProjectDoc KnowledgeStore::projectDoc() const {
    KnowledgeProjectDoc doc;
    doc.songOn = state_.songOn;
    std::copy_if(state_.notes.begin(), state_.notes.end(), std::back_inserter(doc.notes), isSongNote);
    return doc;
}

// The everywhere-notes come first, then this song's, in the order the project file keeps them.
void KnowledgeStore::loadProjectDoc(const KnowledgeProjectDoc& doc) {
    State next;
    next.masterOn = state_.masterOn;
    next.songOn = doc.songOn;
    for (const auto& n : state_.notes)
        if (!isSongNote(n))
            next.notes.push_back(n);
    for (const auto& n : doc.notes)
        next.notes.push_back(n);
    if (next == state_)
        return;
    state_ = std::move(next);
    sendSynchronousChangeMessage();
}

void KnowledgeStore::saveGlobal() const {
    if (globalFile_ == juce::File())
        return;
    juce::Array<juce::var> list;
    for (const auto& n : state_.notes)
        if (!isSongNote(n))
            list.add(knowledge::noteToVar(n));
    auto* obj = new juce::DynamicObject();
    obj->setProperty("version", 1);
    obj->setProperty("masterOn", state_.masterOn);
    obj->setProperty("learnOn", learnOn_);
    obj->setProperty("notes", list);
    globalFile_.getParentDirectory().createDirectory();
    writeTextSafely(globalFile_, juce::JSON::toString(juce::var(obj)));
}

void KnowledgeStore::loadGlobal() {
    if (globalFile_ == juce::File() || !globalFile_.existsAsFile())
        return;
    const auto v = juce::JSON::parse(globalFile_);
    if (!v.isObject())
        return; // a damaged file reads as no notes; the next edit writes a fresh one
    state_.masterOn = !v.hasProperty("masterOn") || static_cast<bool>(v.getProperty("masterOn", true));
    learnOn_ = !v.hasProperty("learnOn") || static_cast<bool>(v.getProperty("learnOn", true));
    if (const auto* list = v.getProperty("notes", {}).getArray())
        for (const auto& item : *list) {
            Note note;
            if (knowledge::noteFromVar(item, Reach::Everywhere, note) &&
                static_cast<int>(state_.notes.size()) < kMaxGlobalNotes)
                state_.notes.push_back(std::move(note));
        }
}

} // namespace synth
