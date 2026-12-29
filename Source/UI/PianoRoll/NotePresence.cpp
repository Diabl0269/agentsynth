#include "NotePresence.h"

#include "UI/Layout/ReducedMotion.h"
#include <set>

namespace synth::ui::pianoroll {

void NotePresence::rememberSelection(const std::function<bool(synth::NoteId)>& isSelected) {
    for (auto& [id, known] : known_)
        known.selected = isSelected(id);
}

void NotePresence::sync(const std::vector<synth::MidiNote>& notes, bool restored) {
    const bool animate = restored && (force_ || owner_.isShowing()) && !animationsOff();
    std::set<synth::NoteId> alive;
    std::vector<std::pair<synth::NoteId, Motion>> started;
    for (const auto& note : notes) {
        alive.insert(note.id);
        const auto motion = motions_.find(note.id);
        if (known_.count(note.id) == 0) {
            // A note coming back mid-shrink grows from where it is drawn.
            if (animate)
                started.push_back(
                    {note.id, {true, motion != motions_.end() ? presenceOf(motion->second) : 0.0f, note, false}});
            else if (motion != motions_.end())
                motions_.erase(motion);
        } else if (motion != motions_.end()) {
            motion->second.note = note;
        }
    }
    for (const auto& [id, known] : known_) {
        if (alive.count(id) != 0)
            continue;
        const auto motion = motions_.find(id);
        if (animate)
            started.push_back(
                {id,
                 {false, motion != motions_.end() ? presenceOf(motion->second) : 1.0f, known.note, known.selected}});
        else if (motion != motions_.end())
            motions_.erase(motion);
    }

    std::map<synth::NoteId, Known> next;
    for (const auto& note : notes) {
        const auto old = known_.find(note.id);
        next[note.id] = {note, old != known_.end() && old->second.selected};
    }
    known_ = std::move(next);

    if (!started.empty()) {
        rebase();
        for (const auto& [id, motion] : started)
            motions_[id] = motion;
        restart();
    }
}

void NotePresence::clear() {
    driver_.stop(vblank_);
    known_.clear();
    motions_.clear();
    progress_ = 0.0f;
}

float NotePresence::presenceOf(const Motion& motion) const {
    const float target = motion.growing ? 1.0f : 0.0f;
    const float curve = prefersReducedMotion() ? progress_
                        : motion.growing       ? easeOutBackGrow(progress_)
                                               : easeInCubic(progress_);
    return motion.from + (target - motion.from) * curve;
}

// The shared clock restarts for a new run, so every running note continues from where it is drawn.
void NotePresence::rebase() {
    for (auto& [id, motion] : motions_)
        motion.from = presenceOf(motion);
    progress_ = 0.0f;
}

void NotePresence::restart() {
    driver_.start(
        vblank_, motionMs(kMs, kReducedMs), [](float t) { return t; },
        [this](float t) {
            progress_ = t;
            owner_.repaint();
        },
        [this] {
            motions_.clear();
            progress_ = 0.0f;
            owner_.repaint();
        });
}

NotePresence::Look NotePresence::lookFor(synth::NoteId id) const {
    const auto motion = motions_.find(id);
    if (motion == motions_.end())
        return {};
    const float value = presenceOf(motion->second);
    if (prefersReducedMotion())
        return {1.0f, juce::jlimit(0.0f, 1.0f, value)};
    return {std::max(0.0f, value), 1.0f};
}

bool NotePresence::wasSelected(synth::NoteId id) const {
    const auto motion = motions_.find(id);
    return motion != motions_.end() && !motion->second.growing && motion->second.selected;
}

void NotePresence::forEachLeaving(const std::function<void(const synth::MidiNote&, bool)>& visit) const {
    for (const auto& [id, motion] : motions_)
        if (!motion.growing)
            visit(motion.note, motion.selected);
}

} // namespace synth::ui::pianoroll
