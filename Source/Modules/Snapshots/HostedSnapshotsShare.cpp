// Concern: a hosted plugin inside a macro that has snapshots. Its parameters then have two possible movers, the card's
// own snapshots and the macro's map, each with a HostedSnapshots of its own on the same instance; one of them moves the
// plugin at a time (ModuleSnapshots::macroReaches), and the other takes the resting values of the first for the
// plugin's own.
#include "HostedSnapshots.h"

#include "MacroSnapshots.h"
#include <algorithm>

namespace synth {

std::unique_ptr<HostedSnapshots> HostedSnapshots::makeShare(ModuleSnapshots& share) {
    auto made = std::make_unique<HostedSnapshots>(share, modSlotBase_);
    made->sibling_ = this;
    if (instance_ != nullptr)
        made->bindSelf(*instance_);
    made->stateRestoredMs_ = stateRestoredMs_.load();
    sibling_.store(made.get(), std::memory_order_release);
    return made;
}

// The module's own half goes first in all of these: letting go, it puts the plugin where the other then finds it.
void HostedSnapshots::bind(juce::AudioPluginInstance& instance) {
    bindSelf(instance);
    if (auto* share = shareHalf()) {
        share->bindSelf(instance);
        owner_.pluginBound();
    }
}

void HostedSnapshots::unbind() {
    unbindSelf();
    if (auto* share = shareHalf())
        share->unbindSelf();
}

void HostedSnapshots::stateRestored() {
    stateRestoredSelf();
    if (auto* share = shareHalf())
        share->stateRestoredSelf();
}

void HostedSnapshots::stateKept() {
    asStored_.reset();
    if (auto* share = shareHalf())
        share->stateKept();
}

void HostedSnapshots::noteProgramChanged() noexcept {
    programChanged_.store(true, std::memory_order_release);
    if (auto* share = shareHalf())
        share->noteProgramChanged();
}

void HostedSnapshots::noteStateChanged() noexcept {
    stateChanged_.store(true, std::memory_order_release);
    if (auto* share = shareHalf())
        share->noteStateChanged();
}

// Once an undo step is over, what it stored has either been taken with the plugin's state or is not wanted any more.
bool HostedSnapshots::isSettled(bool ownerIsSame, bool moves, const juce::StringArray& keptOut,
                                const ModuleSnapshots* leader) {
    const bool restores = owner_.own().restoring_ > 0 || (leader != nullptr && leader->restoring_ > 0);
    if (!restores)
        asStored_.reset();
    return ownerIsSame && moves == moves_ && std::set<juce::String>(keptOut.begin(), keptOut.end()) == keptOut_;
}

void HostedSnapshots::takeShare(List& list, bool moves, const juce::StringArray& keptOut, ModuleSnapshots* leader) {
    if (leader != nullptr && leader->restoring_ > 0)
        beginRestore(MacroSnapshots::ofMember(leader->macro()->leftOut(), owner_.own().uuid_));
    else
        completeLones();
    prepareList(list);
    rememberResting();
    moves_ = moves;
    keptOut_ = {keptOut.begin(), keptOut.end()};
}

void HostedSnapshots::setWatching(bool on) {
    if (on == watching_)
        return;
    watching_ = on;
    if (!on)
        awaitingLone_ = false;
    if (instance_ != nullptr && (on || owner_.list_.empty()))
        listen(on);
}

void HostedSnapshots::fillLone() {
    if (!isSparse() || instance_ == nullptr || owner_.restoring_ > 0)
        return;
    if (isSettling())
        fillIn(owner_.list_[0].plugin, /*whenKnown*/ true);
    else
        fillOne(owner_.list_[0]);
}

void HostedSnapshots::awaitLone() {
    awaitingLone_ = true;
    if (needsTimer() && !isTimerRunning())
        startTimerHz(kCollectHz);
}

void HostedSnapshots::completeMacroLones() {
    auto* share = shareHalf() != nullptr ? shareHalf() : this;
    if (!std::exchange(share->awaitingLone_, false))
        return;
    share->collectEdits();
    for (auto* leader : owner_.own().leaders_)
        leader->macro()->completeLone(owner_.own());
}

bool HostedSnapshots::holdsAll(const SnapshotIdValues& values) {
    if (instance_ != nullptr && params_.empty())
        readParameters();
    return std::all_of(params_.begin(), params_.end(),
                       [&values](const auto& p) { return !p.stored || values.find(p.id) != nullptr; });
}

SnapshotIdValues HostedSnapshots::worthStoring(const SnapshotIdValues& values, bool alone) const {
    if (!alone)
        return values;
    SnapshotIdValues out;
    for (const auto& [id, value] : storedValues(values, alone, nullptr))
        out.set(id, value);
    return out;
}

} // namespace synth
