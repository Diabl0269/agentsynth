// Concern: which of the values a plugin reports are edits by the user, and what an edit does to the snapshots.
//
// Everything arrives as the same callback: the card's knob, the plugin's own window, a mapped controller, a program
// change, a macro inside the plugin that moves other parameters, and the plugin repeating a value the blend wrote,
// perhaps rounded and perhaps late. A gesture (begin and end around the change) is what tells a hand from the rest.
#include "HostedSnapshots.h"

#include <algorithm>
#include <cmath>

namespace synth {

namespace {
constexpr float kSameValue = 1.0e-3f; // a plugin may round what it is given
bool isSame(float a, float b) noexcept { return std::abs(a - b) <= kSameValue; }
} // namespace

bool HostedSnapshots::blendWroteLately() const noexcept {
    const auto now = juce::Time::getMillisecondCounter();
    const auto lately = [now](const HostedSnapshotBlend& blend) {
        return blend.writes() != 0 && (int)(now - blend.lastWriteMs()) < echoWindowMs_.load();
    };
    return lately(blend_) || (sibling() != nullptr && lately(sibling()->blend_));
}

// A lone snapshot read back from storage leaves out what equals the plugin's own values, and a plugin may restore those
// after its setStateInformation has returned.
void HostedSnapshots::startSettling() noexcept { stateRestoredMs_ = juce::Time::getMillisecondCounter(); }

bool HostedSnapshots::isSettling() const noexcept {
    return (int)(juce::Time::getMillisecondCounter() - stateRestoredMs_.load()) < settleWindowMs_.load();
}

bool HostedSnapshots::needsTimer() const noexcept {
    return instance_ != nullptr && (blends() || isSparse() || awaitingLone_);
}

void HostedSnapshots::timerCallback() {
    collectEdits();
    if (!isSettling())
        completeMacroLones();
    if (!needsTimer())
        stopTimer();
}

// Before the plugin's own values change: what a lone snapshot left out is what they are now. Both halves hear of a
// change, one after the other, so the first to take it in completes what the other holds too.
void HostedSnapshots::completeLones() {
    if (isSparse())
        fillOne(owner_.list_[0]);
    if (auto* other = sibling(); other != nullptr && other->isSparse()) {
        other->collectEdits(); // what still arrived of the plugin's state
        if (other->isSparse())
            other->fillOne(other->owner_.list_[0]);
    }
    completeMacroLones();
}

// Any thread. Only a hand's value on the message thread is taken at once: a gesture has to reach the snapshot before
// the undo step around it is recorded. The first value of a gesture may still be the echo of the blend it stopped.
void HostedSnapshots::parameterValueChanged(int index, float newValue) {
    if (index < 0 || index >= (int)params_.size() || !std::isfinite(newValue))
        return;
    const float value = juce::jlimit(0.0f, 1.0f, newValue);
    auto& reported = reported_[(size_t)index];
    const int gesture = reported.gesture.load(std::memory_order_acquire);
    if (juce::MessageManager::existsAndIsCurrentThread()) {
        if (owner_.restoring_ > 0) {
            ownValue_[(size_t)index] = value;
            reported.moved.store(false, std::memory_order_relaxed);
            return;
        }
        if (gesture == Reported::OnMessageThread) {
            auto& slot = slotFor(params_[(size_t)index].id);
            if (!reported.handMoved && blendWroteLately() && isSame(value, slot.played.load()))
                return;
            reported.handMoved = true;
            slot.noteValue(value);
            edit(index, value, reported.before.load(std::memory_order_relaxed));
            return;
        }
    }
    reported.value.store(value, std::memory_order_relaxed);
    if (gesture == Reported::Elsewhere)
        reported.byHand.store(true, std::memory_order_relaxed);
    if (blendWroteLately()) // judged now: the message thread may take this in much later
        reported.nearWrite.store(true, std::memory_order_relaxed);
    reported.settling.store(isSettling(), std::memory_order_relaxed);
    reported.moved.store(true, std::memory_order_release);
    anyReported_.store(true, std::memory_order_release);
}

void HostedSnapshots::parameterGestureChanged(int index, bool starting) {
    if (index < 0 || index >= (int)params_.size())
        return;
    auto& reported = reported_[(size_t)index];
    if (!juce::MessageManager::existsAndIsCurrentThread()) {
        const auto* base = starting ? modSlotBase_(index) : nullptr;
        reported.before.store(base != nullptr ? base->load(std::memory_order_relaxed) : -1.0f);
        reported.gesture.store(starting ? Reported::Elsewhere : Reported::None, std::memory_order_release);
        return;
    }
    const auto& p = params_[(size_t)index];
    if (starting) {
        collectEdits();
        reported.handMoved = false;
        reported.before.store(ownValue(index), std::memory_order_relaxed);
        slotFor(p.id).noteValue(restingValue(p.id).value_or(ownValue(index)));
    }
    reported.gesture.store(starting ? Reported::OnMessageThread : Reported::None, std::memory_order_release);
    slotFor(p.id).setHandDown(starting);
    if (starting) // setHandDown forgets the last hold's value; this one has none yet
        slotFor(p.id).valueNoted.store(false, std::memory_order_relaxed);
}

// Without a gesture, one parameter moving on its own is an edit, unless the blend or a lane wrote lately (it may be an
// echo, or something the write set off inside the plugin) or a cable moves it. Several at once, or a program change,
// are the plugin's doing: those the snapshots move return to the blend, the others are the plugin's own. Right after
// its state was put back they are that state arriving, which a lone snapshot's left-out values stand for.
void HostedSnapshots::collectEdits() {
    if (collecting_ || !listening_ || !juce::MessageManager::existsAndIsCurrentThread())
        return;
    const bool program = programChanged_.exchange(false, std::memory_order_acquire);
    const bool state = stateChanged_.exchange(false, std::memory_order_acquire);
    const bool lately = blendWroteLately();
    if (program || (state && !lately))
        ++changes_;
    if (!anyReported_.exchange(false, std::memory_order_acquire) && !program)
        return;
    const juce::ScopedValueSetter<bool> guard(collecting_, true);

    struct Move {
        int index;
        float value;
        bool byHand;
        bool nearWrite;
    };
    std::vector<Move> moves;
    for (int i = 0; i < (int)params_.size(); ++i) {
        auto& reported = reported_[(size_t)i];
        if (!reported.moved.exchange(false, std::memory_order_acquire))
            continue;
        const float value = reported.value.load(std::memory_order_relaxed);
        const bool byHand = reported.byHand.exchange(false, std::memory_order_relaxed);
        const bool nearWrite = reported.nearWrite.exchange(false, std::memory_order_relaxed) || lately;
        const auto& id = params_[(size_t)i].id;
        if (siblingDrives(id))
            continue; // it hears of this too, and the value is its own
        const bool awaits = isSparse() || awaitingLone_ ||
                            (!blends() && sibling() != nullptr && (sibling()->isSparse() || sibling()->awaitingLone_));
        if (awaits && !byHand && !drives(id) && reported.settling.load(std::memory_order_relaxed)) {
            if (modSlotBase_(i) == nullptr && value != ownValue(i)) {
                ownValue_[(size_t)i] = value;
                ++changes_;
            }
            continue;
        }
        const auto resting = restingValue(id);
        if (byHand || (resting.has_value() ? !isSame(value, *resting) : value != ownValue(i)))
            moves.push_back({i, value, byHand, nearWrite});
    }
    for (const auto& move : moves) {
        const auto id = params_[(size_t)move.index].id;
        auto& slot = slotFor(id);
        const bool lane = slot.laneWrote.load(std::memory_order_relaxed) && !drives(id) &&
                          slot.laneWrote.exchange(false, std::memory_order_relaxed);
        const bool moved = lane || modSlotBase_(move.index) != nullptr;
        if (move.byHand || (moves.size() == 1 && !program && !move.nearWrite && !moved)) {
            slot.setHandDown(true); // as a hand that let go at once: heard before it glides back
            slot.noteValue(move.value);
            const float before = reported_[(size_t)move.index].before.load(std::memory_order_relaxed);
            edit(move.index, move.value, move.byHand && before >= 0.0f ? before : ownValue(move.index));
            slot.setHandDown(false);
        } else if (drives(id)) {
            if (!lately) {
                slot.reassert.store(true, std::memory_order_release);
                ++changes_;
            }
        } else if (!moved) {
            completeLones();
            ownValue_[(size_t)move.index] = move.value;
            changes_ += lately ? 0u : 1u;
        }
    }
    if (program)
        for (size_t p = 0; p < ids_.size(); ++p)
            slotFor(ids_[p]).reassert.store(true, std::memory_order_release);
}

// The user set a parameter: in the selected snapshot, or the nearest. One that was the same in all of them until now
// gets the value it had in the others. With fewer than two snapshots a knob is just a knob.
void HostedSnapshots::edit(int index, float value, float before) {
    ++changes_;
    completeLones();
    asStored_.reset();
    const auto& p = params_[(size_t)index];
    auto& list = owner_.list_;
    if (!blends() || keptOut_.contains(p.id) || !p.stored) {
        ownValue_[(size_t)index] = value;
        return;
    }
    auto& target = list[(size_t)owner_.editTarget()];
    if (differingIndex(p.id) < 0) {
        if (value == before)
            return;
        if ((int)ids_.size() >= kMaxDriven) {
            leftOut_.insert(p.id);
            ownValue_[(size_t)index] = value;
            return;
        }
        leftOut_.erase(p.id);
        for (auto& s : list)
            s.plugin.set(p.id, before);
    } else if (const auto* now = target.plugin.find(p.id); now != nullptr && *now == value) {
        return;
    }
    rememberResting();
    target.plugin.set(p.id, value);
    windowEdits_[{target.id, p.id}] = value;
    if (std::all_of(list.begin(), list.end(), [&](const auto& s) { return *s.plugin.find(p.id) == value; })) {
        for (auto& s : list)
            s.plugin.erase(p.id);
        restingBefore_->insert_or_assign(p.id, value);
    }
    owner_.publish();
}

void HostedSnapshots::overlayWindowEdits(List& list) const {
    if (list.size() < 2)
        return;
    for (const auto& [key, value] : windowEdits_)
        for (auto& s : list)
            if (s.id == key.first)
                s.plugin.set(key.second, value);
}

// Keeps windowEdits_ to what `list` still says: a value changed on purpose since is no longer the window's. With
// `takeItsValues`, for a restore that covers the plugin too, the edits stay as they were at that step.
void HostedSnapshots::followList(const List& list, bool takeItsValues) {
    for (auto it = windowEdits_.begin(); it != windowEdits_.end();) {
        const auto s = std::find_if(list.begin(), list.end(), [&](const auto& o) { return o.id == it->first.first; });
        const auto* value = s != list.end() ? s->plugin.find(it->first.second) : nullptr;
        if (value == nullptr || (*value != it->second && !takeItsValues)) {
            it = windowEdits_.erase(it);
            continue;
        }
        it->second = *value;
        ++it;
    }
}

} // namespace synth
