#pragma once

// The everyday note fixes of the piano roll's Functions menu, as pure maths over a clip's notes (the quantise
// pattern: no document, no undo, no UI). plan() answers what each target note becomes; the caller writes the changes
// into the document as one undo step. Targets are the notes it is given (the selection, or every note when nothing is
// selected); a note not in the target set is never read as a neighbour.

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace synth::midifn {

enum class Kind {
    Legato,          // each note reaches the next note's start (the last one is left alone)
    FixedLength,     // every note gets the same length, `amount` beats
    Transpose,       // every note moves `amount` semitones, held inside 0..127
    ScaleVelocity,   // every velocity times `amount` percent, held inside 1..127
    SetVelocity,     // every velocity becomes `amount`
    DeleteOverlaps,  // of two notes of one pitch that overlap, the later one goes
    DeleteDuplicates // of two notes of one pitch that start together, the later one goes
};

struct Request {
    Kind kind = Kind::Legato;
    double amount = 0.0;
};

// What one note becomes. `remove` means the note is deleted and the other fields are not read.
struct Change {
    NoteId id;
    double startBeat = 0.0;
    double lengthBeats = 0.0;
    int pitch = 60;
    int velocity = 100;
    bool remove = false;
};

// A FixedLength request with this amount means "one grid step"; the caller reads the grid.
constexpr double kGridStep = 0.0;

constexpr double kEpsilon = 1.0e-9;
constexpr double kMinLengthBeats = 1.0e-3;

namespace detail {

inline Change keep(const MidiNote& note) {
    return {note.id, note.startBeat, note.lengthBeats, note.pitch, note.velocity, false};
}

inline bool differs(const Change& change, const MidiNote& note) {
    return change.remove || std::abs(change.startBeat - note.startBeat) > kEpsilon ||
           std::abs(change.lengthBeats - note.lengthBeats) > kEpsilon || change.pitch != note.pitch ||
           change.velocity != note.velocity;
}

inline void legato(const std::vector<const MidiNote*>& targets, std::vector<Change>& out) {
    std::set<double> starts;
    for (const auto* note : targets)
        starts.insert(note->startBeat);
    for (const auto* note : targets) {
        const auto next = std::find_if(starts.begin(), starts.end(),
                                       [&](double start) { return start > note->startBeat + kEpsilon; });
        auto change = keep(*note);
        if (next != starts.end())
            change.lengthBeats = *next - note->startBeat;
        out.push_back(change);
    }
}

// Walks each pitch's notes in start order. A note is dropped when it starts before the end of the last kept one
// (`needsOverlap`) or at the same start (not `needsOverlap`).
inline void deleteLaterNotes(const std::vector<const MidiNote*>& targets, bool needsOverlap, std::vector<Change>& out) {
    std::map<int, std::vector<const MidiNote*>> byPitch;
    for (const auto* note : targets)
        byPitch[note->pitch].push_back(note);
    for (auto& [pitch, notes] : byPitch) {
        std::stable_sort(notes.begin(), notes.end(),
                         [](const MidiNote* a, const MidiNote* b) { return a->startBeat < b->startBeat; });
        const MidiNote* last = nullptr;
        for (const auto* note : notes) {
            const bool hit =
                last != nullptr && (needsOverlap ? note->startBeat < last->startBeat + last->lengthBeats - kEpsilon
                                                 : std::abs(note->startBeat - last->startBeat) <= kEpsilon);
            if (hit) {
                auto gone = keep(*note);
                gone.remove = true;
                out.push_back(gone);
            } else {
                last = note;
                out.push_back(keep(*note));
            }
        }
    }
}

} // namespace detail

// The changes `request` makes to the notes of `notes` named in `targetIds`; a note it leaves as it is is not listed.
// A bad amount (not finite, or a non-positive fixed length or velocity) changes nothing.
inline std::vector<Change> plan(const std::vector<MidiNote>& notes, const std::vector<NoteId>& targetIds,
                                const Request& request) {
    if (!std::isfinite(request.amount))
        return {};
    std::vector<const MidiNote*> targets;
    for (const auto& note : notes)
        if (std::find(targetIds.begin(), targetIds.end(), note.id) != targetIds.end())
            targets.push_back(&note);

    std::vector<Change> all;
    switch (request.kind) {
    case Kind::Legato:
        detail::legato(targets, all);
        break;
    case Kind::DeleteOverlaps:
    case Kind::DeleteDuplicates:
        detail::deleteLaterNotes(targets, request.kind == Kind::DeleteOverlaps, all);
        break;
    case Kind::FixedLength:
        if (request.amount < kMinLengthBeats)
            return {};
        for (const auto* note : targets) {
            auto change = detail::keep(*note);
            change.lengthBeats = request.amount;
            all.push_back(change);
        }
        break;
    case Kind::Transpose:
        for (const auto* note : targets) {
            auto change = detail::keep(*note);
            change.pitch = std::clamp(note->pitch + static_cast<int>(std::lround(request.amount)), 0, 127);
            all.push_back(change);
        }
        break;
    case Kind::ScaleVelocity:
    case Kind::SetVelocity:
        if (request.amount <= 0.0)
            return {};
        for (const auto* note : targets) {
            auto change = detail::keep(*note);
            const double value =
                request.kind == Kind::SetVelocity ? request.amount : note->velocity * request.amount / 100.0;
            change.velocity = std::clamp(static_cast<int>(std::lround(value)), 1, 127);
            all.push_back(change);
        }
        break;
    }

    std::vector<Change> changed;
    for (const auto& change : all) {
        const auto source =
            std::find_if(notes.begin(), notes.end(), [&](const MidiNote& n) { return n.id == change.id; });
        if (source != notes.end() && detail::differs(change, *source))
            changed.push_back(change);
    }
    return changed;
}

// A rebindable verb: the action id the key and the command palette share, and what it does.
struct Verb {
    const char* actionId;
    Request request;
};

inline const std::vector<Verb>& verbs() {
    static const std::vector<Verb> table = {{"pianoRollLegato", {Kind::Legato, 0.0}},
                                            {"pianoRollFixedLength", {Kind::FixedLength, kGridStep}},
                                            {"pianoRollDeleteOverlaps", {Kind::DeleteOverlaps, 0.0}},
                                            {"pianoRollDeleteDuplicates", {Kind::DeleteDuplicates, 0.0}},
                                            {"pianoRollVelocityUp", {Kind::ScaleVelocity, 110.0}},
                                            {"pianoRollVelocityDown", {Kind::ScaleVelocity, 90.0}}};
    return table;
}

// One row of the Functions menu; `group` is its submenu's name, empty for a row on the menu itself.
struct MenuItem {
    std::string group;
    std::string label;
    Request request;
};

inline const std::vector<MenuItem>& menuItems() {
    static const std::vector<MenuItem> table = [] {
        std::vector<MenuItem> items;
        items.push_back({"", "Legato", {Kind::Legato, 0.0}});
        items.push_back({"Fixed length", "Grid step", {Kind::FixedLength, kGridStep}});
        const std::pair<const char*, double> lengths[] = {
            {"1/16 note", 0.25}, {"1/8 note", 0.5}, {"1/4 note", 1.0}, {"1/2 note", 2.0}, {"Whole note", 4.0}};
        for (const auto& [label, beats] : lengths)
            items.push_back({"Fixed length", label, {Kind::FixedLength, beats}});
        for (const int sign : {1, -1})
            for (const int steps : {1, 2, 3, 4, 5, 6, 7, 12})
                items.push_back({"Transpose",
                                 std::string(sign > 0 ? "Up " : "Down ") + std::to_string(steps) +
                                     (steps == 1 ? " semitone" : " semitones"),
                                 {Kind::Transpose, double(sign * steps)}});
        for (const int percent : {50, 75, 90, 110, 125, 150})
            items.push_back({"Scale velocity", std::to_string(percent) + "%", {Kind::ScaleVelocity, double(percent)}});
        for (const int value : {32, 64, 80, 100, 127})
            items.push_back({"Set velocity", std::to_string(value), {Kind::SetVelocity, double(value)}});
        items.push_back({"", "Delete overlapping notes", {Kind::DeleteOverlaps, 0.0}});
        items.push_back({"", "Delete duplicate notes", {Kind::DeleteDuplicates, 0.0}});
        return items;
    }();
    return table;
}

} // namespace synth::midifn
