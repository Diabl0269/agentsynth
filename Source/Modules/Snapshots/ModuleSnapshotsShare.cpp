// Concern: a module as the member of a macro that has snapshots. The macro's map never writes into the module: the
// module gets a second set of snapshots, its share, that blends the macro's values in the module's own blend step, with
// the ring the engine read once for the whole render pass.
#include "HostedSnapshots.h"
#include "MacroSnapshots.h"
#include <algorithm>
#include <utility>

namespace synth {

// One owner per parameter: the module's own snapshots, then the nearest macro whose map blends. A module's own Snap X,
// Y and Z are never its own snapshots', so they are what is left for the macro.
bool ModuleSnapshots::macroReaches(const ModuleSnapshots& leader, bool snapAxes) const {
    if (snapAxes != isBlending())
        return false;
    for (const auto* nearer : leaders_) {
        if (nearer == &leader)
            return true;
        if (nearer->isBlending())
            return false;
    }
    return false;
}

void ModuleSnapshots::setLeaders(const juce::String& uuid, const std::vector<ModuleSnapshots*>& leaders) {
    if (leaders.empty() && leaders_.empty())
        return;
    for (auto* leader : leaders_)
        leader->macro_->unbound(*this);
    uuid_ = uuid;
    leaders_ = leaders;
    for (auto* leader : leaders_)
        leader->macro_->bound(uuid_, *this);
    if (share_ == nullptr) {
        share_.reset(new ModuleSnapshots(*this));
        if (hosted_ != nullptr)
            share_->addHosted(hosted_->makeShare(*share_));
        playingShare_.store(share_.get(), std::memory_order_release);
    }
    relink(PutBack::Yes);
}

// `released` holds what the module's own snapshots rested at, when they have just let go: the audio thread may still
// have written one more blend into the live values.
void ModuleSnapshots::relink(PutBack putBack, const std::vector<float>* released) {
    if (share_ == nullptr)
        return;
    if (hosted_ != nullptr) {
        hosted_->fillLone();
        share_->hosted_->setWatching(
            std::any_of(leaders_.begin(), leaders_.end(), [](const auto* leader) { return !leader->list_.empty(); }));
    }
    ModuleSnapshots* driving = nullptr;
    for (auto* leader : leaders_) {
        if (putBack == PutBack::Yes)
            leader->macro_->fill(*this, released);
        if (driving == nullptr && leader->isBlending())
            driving = leader;
    }
    share_->follow(driving, putBack);
}

// On a share. A value the macro does not hold (while an undo step is half restored) reads as the live one.
void ModuleSnapshots::follow(ModuleSnapshots* leader, PutBack putBack) {
    if (hosted_ != nullptr && leader_ != nullptr && leader != nullptr && leader != leader_)
        follow(nullptr, putBack); // the snapshots of two maps may have the same ids
    std::vector<ModuleSnapshot> list;
    std::vector<char> keptOut(params_.size(), 1);
    juce::StringArray pluginKeptOut;
    const bool movesPlugin = hosted_ != nullptr && leader != nullptr && shareOf_->macroReaches(*leader, false);
    if (movesPlugin)
        pluginKeptOut = leader->macro_->ofMember(leader->macro_->keptOut_, shareOf_->uuid_);
    if (leader != nullptr) {
        const auto& uuid = shareOf_->uuid_;
        for (size_t p = 0; p < params_.size(); ++p)
            if (shareOf_->macroMayDrive(*leader, p) && !leader->macro_->isKeptOut(uuid, params_[p]->paramID))
                keptOut[p] = 0;
        for (const auto& s : leader->list_) {
            ModuleSnapshot mine;
            mine.name = s.name;
            mine.position = s.position;
            mine.id = s.id;
            const auto held = s.members.find(uuid);
            for (size_t p = 0; p < params_.size(); ++p) {
                const auto* value = held != s.members.end() ? held->second.values.find(params_[p]->paramID) : nullptr;
                mine.values.push_back(value != nullptr ? *value : keptOut[p] != 0 ? 0.0f : params_[p]->getValue());
            }
            if (movesPlugin && held != s.members.end())
                mine.plugin = held->second.plugin;
            list.push_back(std::move(mine));
        }
    }
    const bool isSame = leader == leader_ && list == list_ && keptOut == keptOut_;
    if (hosted_ == nullptr ? isSame : hosted_->isSettled(isSame, movesPlugin, pluginKeptOut, leader))
        return;
    const bool putsBack = putBack == PutBack::Yes && isBlending();
    const auto resting = putsBack ? restingValues() : std::vector<float>();
    if (hosted_ != nullptr)
        hosted_->takeShare(list, movesPlugin, pluginKeptOut, leader);
    const auto before = std::exchange(keptOut_, std::move(keptOut));
    leader_ = leader;
    list_ = std::move(list);
    count_.store((int)list_.size(), std::memory_order_relaxed);
    markActive(isBlending());
    if (restoring_ > 0)
        blend_.dropHolds();
    if (restoring_ > 0 && hosted_ != nullptr)
        hosted_->dropHolds();
    publish();
    if (hosted_ != nullptr && leader_ == nullptr)
        hosted_->forgetChoices();
    if (!putsBack)
        return;
    const ScopedRestore restore(shareOf_);
    for (size_t p = 0; p < params_.size(); ++p)
        if (before[p] == 0 && (keptOut_[p] != 0 || !isBlending()))
            params_[p]->setValueNotifyingHost(resting[p]);
}

// From the destructor: whoever still points here lets go, and nothing is written into a module that may be going too.
void ModuleSnapshots::leaveMacros() {
    for (auto* leader : leaders_)
        leader->macro_->unbound(*this);
    leaders_.clear();
    if (macro_ == nullptr)
        return;
    const auto members = std::exchange(macro_->bound_, {});
    for (const auto& [uuid, member] : members) {
        std::erase(member->leaders_, this);
        member->relink(PutBack::No);
    }
}

std::shared_ptr<const MacroRing> ModuleSnapshots::macroRing() const {
    return leader_ != nullptr ? leader_->macro_->sharedRing() : nullptr;
}

// The plugin's half of a share says what the list is after an undo; the macro's map gets it through publish().
void ModuleSnapshots::takeHostedList(std::vector<ModuleSnapshot> list) {
    if (shareOf_ == nullptr) {
        setList(std::move(list));
        return;
    }
    if (leader_ == nullptr)
        return;
    hosted_->prepareList(list);
    hosted_->rememberResting();
    list_ = std::move(list);
    count_.store((int)list_.size(), std::memory_order_relaxed);
    publish();
}

void ModuleSnapshots::pluginBound() {
    if (hosted_ == nullptr || share_ == nullptr)
        return;
    for (auto* leader : leaders_)
        leader->macro_->fill(*this, nullptr);
    hosted_->fillLone();
}

void ModuleSnapshots::forgetPluginInMacros() {
    if (hosted_ == nullptr || share_ == nullptr)
        return;
    for (auto* leader : leaders_)
        leader->macro_->forgetPlugin(*this);
    relink(PutBack::Yes);
    share_->hosted_->forgetPlugin();
}

// The map that macroReaches() gives the knob to. Before anything blends the knob is offered by the first map that holds
// a snapshot, the macro's before the module's own single one, which drives nothing until it gets a second.
std::optional<ModuleSnapshots::KeepOut> ModuleSnapshots::keepOutFor(const juce::String& paramId) {
    const auto hasId = [&paramId](const juce::AudioProcessorParameterWithID* param) {
        return param->paramID == paramId;
    };
    const bool stores =
        std::any_of(params_.begin(), params_.end(), hasId) || (hosted_ != nullptr && hosted_->indexOf(paramId) >= 0);
    const bool isAxis = hasId(controls_.x) || hasId(controls_.y) || hasId(controls_.z);
    if (!stores && !(isAxis && isBlending()))
        return {};
    ModuleSnapshots* map = nullptr;
    if (!(stores && isBlending()))
        for (auto* leader : leaders_) {
            if (leader->isBlending()) {
                map = leader;
                break;
            }
            if (map == nullptr && !leader->list_.empty())
                map = leader;
        }
    if (map != nullptr) {
        const auto id = MacroSnapshots::keptOutId(uuid_, paramId);
        return KeepOut{map, id, map->keptOut().contains(id)};
    }
    if (!stores || list_.empty())
        return {};
    return KeepOut{this, paramId, keptOut().contains(paramId)};
}

void ModuleSnapshots::KeepOut::set(bool out) const {
    auto ids = map->keptOut();
    ids.removeString(id);
    if (out)
        ids.add(id);
    map->setKeptOut(ids);
}

void ModuleSnapshots::setMembersKeptOut(const juce::StringArray& ids) {
    juce::StringArray next;
    if (!list_.empty())
        for (const auto& id : ids)
            if (std::find(macro_->members_.begin(), macro_->members_.end(),
                          id.upToFirstOccurrenceOf("/", false, false)) != macro_->members_.end())
                next.addIfNotAlreadyThere(id);
    next.sort(false);
    if (next == macro_->keptOut_)
        return;
    macro_->keptOut_ = next;
    ++generation_;
    macro_->relinkMembers();
}

} // namespace synth
