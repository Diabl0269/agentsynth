// DrumKitPadsSectionKey.cpp -- following the song key on the card: keeping the switch row, the tile notes and the
// picked pad's readout on the key, the per-pad tick and Root edits (one undo step each), and the line naming two
// instrument pads the key lands on the same note.
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumKitPadsSection.h"

namespace synth::ui {

void DrumKitPadsSection::wireFollowControls() {
    grid_.songKey = host_.songKey;
    controls_.onFollowChanged = [this](int index, bool follows) { setPadFollowsKeyUndoably(index, follows); };
    controls_.onRootStep = [this](int delta) {
        const int index = controls_.boundPad();
        const int now = kit_.pad(index).root;
        setPadRootUndoably(index, now < 0 ? 60 : now + delta);
    };
    controls_.onRootTyped = [this](const juce::String& text) {
        if (const auto note = synth::drums::parseNote(text))
            setPadRootUndoably(controls_.boundPad(), *note);
        controls_.refresh();
    };
}

// Every tick: the song key and the switch live outside the pad table, and each view only repaints what moved.
void DrumKitPadsSection::refreshFollow() {
    keyRow_.refresh(host_.songKey ? host_.songKey() : std::nullopt);
    grid_.refreshNotes();
    controls_.refreshFollow();
    if (const auto shared = sharedNoteText(); shared != shownShared_) {
        shownShared_ = shared;
        refreshCaption();
    }
}

void DrumKitPadsSection::setPadFollowsKeyUndoably(int index, bool follows) {
    if (kit_.pad(index).followsKey == follows)
        return;
    editPadUndoably([&] { return kit_.setPadFollowsKey(index, follows); });
}

void DrumKitPadsSection::setPadRootUndoably(int index, int note) {
    note = juce::jlimit(0, 127, note);
    if (kit_.pad(index).root == note)
        return;
    editPadUndoably([&] { return kit_.setPadRoot(index, note); });
}

juce::String DrumKitPadsSection::sharedNoteText() const {
    const auto key = host_.songKey ? host_.songKey() : std::nullopt;
    if (!key.has_value() || !kit_.followsSongKey())
        return {};
    for (int i = 0; i < kit_.padCount(); ++i) {
        const auto& a = kit_.pad(i);
        if (a.kind != synth::drums::PadKind::Instrument)
            continue;
        for (int j = i + 1; j < kit_.padCount(); ++j) {
            const auto& b = kit_.pad(j);
            if (b.kind != synth::drums::PadKind::Instrument)
                continue;
            const int note = kit_.soundingNote(i, key);
            // Only worth saying when the key put them together.
            if (note == kit_.soundingNote(j, key) && kit_.padPitch(i).own != kit_.padPitch(j).own)
                return a.name + " and " + b.name + " both sound " + synth::drums::noteName(note);
        }
    }
    return {};
}

} // namespace synth::ui
