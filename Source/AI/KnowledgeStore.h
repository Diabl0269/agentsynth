#pragma once

// KnowledgeStore.h -- the notes the AI assistant reads with each request ("Knowledge", docs/ai/knowledge.md), their
// two switches and where they live. Notes that apply everywhere and the master switch are kept on this computer (one
// JSON file under the user settings folder); this song's notes and its switch belong to the project file
// (KnowledgeProjectDoc). One ordered list holds both, in the order the card shows them.
//
// Every edit records ONE change (before and after) through the recorder the app installs, so undo and redo, the dirty
// mark and autosave follow from the app's own undo manager; with no recorder (a test, a harness) edits just apply.
#include "AI/KnowledgeNote.h"
#include "AI/KnowledgeProjectDoc.h"
#include <functional>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

namespace synth {

class KnowledgeStore : public juce::ChangeBroadcaster {
public:
    /** `globalFile` is where the everywhere-notes and the master switch are kept (empty: nothing is read or written,
     *  which is what a test with no files wants). It is read at once. */
    explicit KnowledgeStore(juce::File globalFile = {});
    ~KnowledgeStore() override;

    /** Reads the everywhere-notes and the master switch from `file` (replacing those held now) and keeps them there. */
    void setGlobalFile(juce::File file);

    /** `<user settings folder>/Knowledge/notes.json`. */
    static juce::File defaultGlobalFile();

    // ---- Reading ----
    const knowledge::State& state() const noexcept { return state_; }
    const std::vector<knowledge::Note>& notes() const noexcept { return state_.notes; }
    bool masterOn() const noexcept { return state_.masterOn; }
    bool songOn() const noexcept { return state_.songOn; }
    /** "Learn from my edits": whether a future learner may write new Learned notes (default on). Only the switch
     *  exists now; nothing learns yet. Kept with the notes on this computer; not an undo step. */
    bool learnFromEditsOn() const noexcept { return learnOn_; }
    /** How many notes are Learned (any reach), and how many apply everywhere (what "Delete all" removes). */
    int learnedCount() const;
    int globalCount() const;
    /** The lines the next request carries (empty = send nothing). */
    juce::StringArray linesToSend() const { return knowledge::linesToSend(state_); }
    /** The same lines as a JSON array for a request body; void when there are none, so the field is left out. */
    juce::var tasteProfileVar() const;
    /** The note with `id`, or null. */
    const knowledge::Note* find(const juce::String& id) const;
    int indexOf(const juce::String& id) const;

    // ---- Editing (each is one recorded change) ----
    /** Adds a note at the end; returns its id, or empty when the text is empty after trimming. */
    juce::String addNote(const juce::String& text, knowledge::Reach reach);
    /** New text and reach for a note; it becomes "From you". False when the id is unknown or the text is empty. */
    bool editNote(const juce::String& id, const juce::String& text, knowledge::Reach reach);
    bool setNoteEnabled(const juce::String& id, bool enabled);
    /** Removes the note; false when the id is unknown. */
    bool removeNote(const juce::String& id);
    void setMasterOn(bool on);
    void setSongOn(bool on);
    void setLearnFromEditsOn(bool on);
    /** Removes every Learned note (notes the user wrote stay) as one change; returns how many went. */
    int removeLearnedNotes();
    /** Removes every note that applies everywhere (the user's own and Learned) as one change; this song's notes stay,
     *  they belong to the project. Returns how many went. */
    int removeAllGlobalNotes();

    // ---- Undo support: what the app's undo steps call. No recorder call, no new step. ----
    void restoreState(const knowledge::State& state);
    /** True while restoreState() is telling the listeners. */
    bool isRestoring() const noexcept { return restoring_; }

    /** Called after every edit with the state before and after, and whether the project file holds a part of the change
     *  (a "This song" note, or the song switch), so a change that touches only this computer may leave the project
     *  unmarked. */
    using Recorder =
        std::function<void(const knowledge::State& before, const knowledge::State& after, bool songScoped)>;
    void setRecorder(Recorder recorder) { recorder_ = std::move(recorder); }

    // ---- The project ----
    /** What the project file keeps of the state now. */
    KnowledgeProjectDoc projectDoc() const;
    /** A project was opened (or a new one started: pass a default doc): this song's notes and switch become `doc`'s,
     *  the everywhere-notes stay. Not an edit, so not recorded. */
    void loadProjectDoc(const KnowledgeProjectDoc& doc);

private:
    void commit(const knowledge::State& before);
    int removeWhere(const std::function<bool(const knowledge::Note&)>& drop);
    void saveGlobal() const;
    void loadGlobal();
    static bool touchesSong(const knowledge::State& a, const knowledge::State& b);

    juce::File globalFile_;
    knowledge::State state_;
    bool restoring_ = false;
    bool learnOn_ = true;
    Recorder recorder_;
};

} // namespace synth
