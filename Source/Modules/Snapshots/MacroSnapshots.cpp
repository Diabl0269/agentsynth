#include "MacroSnapshots.h"
#include "MacroSnapshotsModule.h"
#include "Modules/Snapshots/RestingValue.h"

#include "HostedSnapshots.h"
#include "Modules/Shapes/MorphShapes.h"
#include <algorithm>
#include <set>

MacroSnapshotsModule::MacroSnapshotsModule()
    : ModuleBase("Macro Snapshots", 0, 0, synth::WithSnapshots{}) {
    addSnapshotParameters();
    getSnapshots()->addMacro();
}

namespace synth {

namespace {

constexpr const char* kValuesKey = "values";
constexpr const char* kPluginKey = "plugin";
constexpr const char* kKeptOutKey = "keptOut";
constexpr const char* kLeftOutKey = "leftOut";
constexpr const char* kItemsKey = "items";

juce::String memberOf(const juce::String& id) { return id.upToFirstOccurrenceOf("/", false, false); }
juce::String paramOf(const juce::String& id) { return id.fromFirstOccurrenceOf("/", false, false); }

template <typename Predicate>
void eraseIds(juce::StringArray& ids, const Predicate& goes) {
    for (int i = ids.size(); --i >= 0;)
        if (goes(ids[i]))
            ids.remove(i);
}

juce::var toObject(const SnapshotIdValues& values) {
    auto* object = new juce::DynamicObject();
    for (const auto& [id, value] : values.all())
        object->setProperty(id, (double)value);
    return juce::var(object);
}

SnapshotIdValues fromObject(const juce::var& v) {
    SnapshotIdValues out;
    if (const auto* object = v.getDynamicObject())
        for (const auto& [id, value] : object->getProperties())
            if (morph::isFiniteNumber(value))
                out.set(id.toString(), juce::jlimit(0.0f, 1.0f, (float)(double)value));
    return out;
}

} // namespace

MacroSnapshots::MacroSnapshots(ModuleSnapshots& leader)
    : leader_(leader) {}

MacroSnapshots::~MacroSnapshots() = default;

void ModuleSnapshots::addMacro() { macro_ = std::make_unique<MacroSnapshots>(*this); }

void MacroSnapshots::unbound(const ModuleSnapshots& member) {
    std::erase_if(bound_, [&member](const auto& entry) { return entry.second == &member; });
}

void MacroSnapshots::relinkMembers() {
    for (const auto& [uuid, member] : bound_)
        member->relink(ModuleSnapshots::PutBack::Yes);
}

bool MacroSnapshots::anyMember(const std::function<bool(const ModuleSnapshots& share)>& test) const {
    return std::any_of(bound_.begin(), bound_.end(), [&](const auto& entry) {
        const auto* member = entry.second;
        return member->drivingMacro() == &leader_ && test(*member->share_);
    });
}

void MacroSnapshots::setMembers(const std::vector<juce::String>& uuids) {
    if (uuids == members_)
        return;
    completeLones();
    members_ = uuids;
    const std::set<juce::String> stay(uuids.begin(), uuids.end());
    const auto left = [&stay](const auto& entry) { return stay.count(entry.first) == 0; };
    const auto before = bound_;
    std::erase_if(bound_, left);
    for (const auto& entry : before)
        if (left(entry)) {
            std::erase(entry.second->leaders_, &leader_);
            entry.second->relink(ModuleSnapshots::PutBack::Yes);
        }
    for (auto& snapshot : leader_.list_)
        std::erase_if(snapshot.members, left);
    std::erase_if(sparse_, left);
    for (auto* ids : {&keptOut_, &leftOut_})
        eraseIds(*ids, [&stay](const juce::String& id) { return stay.count(memberOf(id)) == 0; });
    ++leader_.generation_;
}

// What each member shows now, of the parameters this map would move.
void MacroSnapshots::capture(ModuleSnapshot& into) const {
    for (const auto& [uuid, member] : bound_) {
        const auto& params = member->share_->params_;
        for (size_t p = 0; p < params.size(); ++p)
            if (member->macroMayDrive(leader_, p))
                into.members[uuid].values.set(params[p]->paramID, shownValueOf(*params[p]));
        if (auto* plugin = member->share_->hosted_.get(); plugin != nullptr && member->macroReaches(leader_, false))
            into.members[uuid].plugin = plugin->capture();
    }
}

// Every snapshot holds every parameter it moves, so a module (or a parameter an older project did not know) that joins
// later rests where it is, in all of them, until it is edited. Not in an undo step, which says itself what they hold.
void MacroSnapshots::fill(ModuleSnapshots& member, const std::vector<float>* released) {
    takeWhole(member);
    if (leader_.list_.empty() || leader_.restoring_ > 0 || member.restoring_ > 0)
        return;
    const auto& params = member.share_->params_;
    bool changed = false;
    for (size_t p = 0; p < params.size(); ++p) {
        if (!member.macroMayDrive(leader_, p))
            continue;
        std::optional<float> now;
        for (auto& snapshot : leader_.list_) {
            auto& values = snapshot.members[member.uuid_].values;
            if (values.find(params[p]->paramID) != nullptr)
                continue;
            if (!now.has_value())
                now = released != nullptr && p < released->size() ? (*released)[p] : shownValueOf(*params[p]);
            values.set(params[p]->paramID, *now);
            changed = true;
        }
    }
    if (changed)
        ++leader_.generation_;
    fillPlugin(member);
}

// Two snapshots or more store what differs only (HostedSnapshots::fillAndTrim); a lone one holds everything. A plugin
// may report the values its state holds only some time after it was put back, so until then they are left open.
void MacroSnapshots::fillPlugin(ModuleSnapshots& member) {
    auto* plugin = member.share_->hosted_.get();
    if (plugin == nullptr || leader_.list_.size() != 1 || !member.macroReaches(leader_, false))
        return;
    const auto& uuid = member.uuid_;
    if (plugin->holdsAll(leader_.list_[0].members[uuid].plugin))
        return;
    plugin->collectEdits();
    ++leader_.generation_;
    if (!plugin->fillIn(leader_.list_[0].members[uuid].plugin, /*whenKnown*/ true)) {
        if (auto& key = sparse_[uuid]; key.isEmpty())
            key = juce::Uuid().toString();
        plugin->awaitLone();
        return;
    }
    if (const auto read = sparse_.find(uuid); read != sparse_.end()) {
        plugin->rememberWhole(read->second, leader_.list_[0].members[uuid].plugin);
        sparse_.erase(read);
    }
}

void MacroSnapshots::completeLone(ModuleSnapshots& member) {
    const auto read = sparse_.find(member.uuid_);
    auto* plugin = member.share_ != nullptr ? member.share_->hosted_.get() : nullptr;
    if (read == sparse_.end() || plugin == nullptr || plugin->params_.empty() || leader_.list_.size() != 1 ||
        !member.macroReaches(leader_, false))
        return;
    auto& held = leader_.list_[0].members[member.uuid_].plugin;
    plugin->fillIn(held, /*whenKnown*/ false);
    plugin->rememberWhole(read->second, held);
    sparse_.erase(read);
    ++leader_.generation_;
}

void MacroSnapshots::completeLones() {
    for (const auto& [uuid, member] : bound_)
        if (auto* plugin = member->share_->hosted_.get(); plugin != nullptr && sparse_.contains(uuid)) {
            plugin->collectEdits();
            completeLone(*member);
        }
}

// A lone snapshot that an undo step brings back has the values it had, wherever the plugin is by now.
void MacroSnapshots::takeWhole(const ModuleSnapshots& member) {
    const auto read = sparse_.find(member.uuid_);
    const auto* plugin = member.share_->hosted_.get();
    if (read == sparse_.end() || plugin == nullptr || leader_.list_.size() != 1)
        return;
    if (const auto* whole = plugin->wholeOf(read->second)) {
        leader_.list_[0].members[member.uuid_].plugin = *whole;
        sparse_.erase(read);
        ++leader_.generation_;
    }
}

// The caller made `list` from the present one, which may have lacked these values then.
void MacroSnapshots::prepareList(std::vector<ModuleSnapshot>& list) {
    completeLones();
    const auto now = leader_.list_.size() == 1 ? leader_.list_[0] : ModuleSnapshot();
    const auto same = std::find_if(list.begin(), list.end(), [&now](const auto& s) { return s.id == now.id; });
    if (now.id != 0 && same != list.end())
        for (const auto& [uuid, held] : now.members)
            if (const auto mine = same->members.find(uuid); mine != same->members.end())
                for (const auto& [id, value] : held.plugin.all())
                    if (mine->second.plugin.find(id) == nullptr)
                        mine->second.plugin.set(id, value);
    if (list.size() != 1 || same == list.end())
        sparse_.clear();
}

juce::StringArray MacroSnapshots::ofMember(const juce::StringArray& ids, const juce::String& uuid) {
    juce::StringArray out;
    for (const auto& id : ids)
        if (memberOf(id) == uuid)
            out.add(paramOf(id));
    return out;
}

void MacroSnapshots::keepPlugin(const juce::String& uuid, const std::vector<ModuleSnapshot>& share,
                                const juce::StringArray& leftOut) {
    bool changed = false;
    for (const auto& mine : share)
        for (auto& snapshot : leader_.list_)
            if (snapshot.id == mine.id)
                if (const auto held = snapshot.members.find(uuid); held != snapshot.members.end()
                                                                       ? !(held->second.plugin == mine.plugin)
                                                                       : !mine.plugin.all().empty()) {
                    snapshot.members[uuid].plugin = mine.plugin;
                    changed = true;
                }
    auto names = leftOut_;
    eraseIds(names, [&uuid](const juce::String& id) { return memberOf(id) == uuid; });
    for (const auto& id : leftOut)
        names.add(keptOutId(uuid, id));
    names.sort(false);
    changed = changed || names != leftOut_;
    leftOut_ = std::move(names);
    if (changed)
        ++leader_.generation_;
}

void MacroSnapshots::forgetPlugin(const ModuleSnapshots& member) {
    for (auto& snapshot : leader_.list_)
        if (const auto held = snapshot.members.find(member.uuid_); held != snapshot.members.end())
            held->second.plugin = {};
    sparse_.erase(member.uuid_);
    eraseIds(leftOut_, [&member](const juce::String& id) { return memberOf(id) == member.uuid_; });
    eraseIds(keptOut_, [&member](const juce::String& id) {
        const auto& own = member.share_->params_;
        return memberOf(id) == member.uuid_ &&
               std::none_of(own.begin(), own.end(), [&id](const auto* p) { return p->paramID == paramOf(id); });
    });
    ++leader_.generation_;
}

void MacroSnapshots::collectEdits() {
    for (const auto& [uuid, member] : bound_)
        if (auto* plugin = member->share_->hosted_.get())
            plugin->collectEdits();
}

void MacroSnapshots::noteEdit(int snapshot, const juce::String& uuid, const juce::String& paramId, float value) {
    if (snapshot < 0 || snapshot >= (int)leader_.list_.size())
        return;
    leader_.list_[(size_t)snapshot].members[uuid].values.set(paramId, value);
    ++leader_.generation_;
}

void MacroSnapshots::toVar(juce::DynamicObject& root) const {
    juce::Array<juce::var> uuids;
    for (const auto& uuid : members_)
        uuids.add(uuid);
    root.setProperty(kMembersKey, uuids);
    if (leftOut_.isEmpty())
        return;
    juce::Array<juce::var> names;
    for (const auto& id : leftOut_)
        names.add(id);
    root.setProperty(kLeftOutKey, names);
}

void MacroSnapshots::toVar(juce::DynamicObject& item, const ModuleSnapshot& snapshot) const {
    auto* members = new juce::DynamicObject();
    for (const auto& [uuid, held] : snapshot.members) {
        auto* member = new juce::DynamicObject();
        member->setProperty(kValuesKey, toObject(held.values));
        const auto found = bound_.find(uuid);
        const auto* hosted = found != bound_.end() ? found->second->share_->hosted_.get() : nullptr;
        const auto plugin =
            hosted != nullptr ? hosted->worthStoring(held.plugin, leader_.list_.size() == 1) : held.plugin;
        if (!plugin.all().empty())
            member->setProperty(kPluginKey, toObject(plugin));
        if (const auto key = wholeKeyFor(uuid, held.plugin); key.isNotEmpty())
            member->setProperty(HostedSnapshots::kWholeKey, key);
        members->setProperty(uuid, juce::var(member));
    }
    item.setProperty(kMembersKey, juce::var(members));
}

juce::String MacroSnapshots::wholeKeyFor(const juce::String& uuid, const SnapshotIdValues& values) const {
    if (leader_.list_.size() != 1)
        return {};
    const auto read = sparse_.find(uuid);
    const auto readKey = read != sparse_.end() ? read->second : juce::String();
    const auto found = bound_.find(uuid);
    auto* hosted = found != bound_.end() ? found->second->share_->hosted_.get() : nullptr;
    if (hosted == nullptr || values.all().empty())
        return readKey;
    return hosted->wholeKeyFor(values, read != sparse_.end() || !hosted->holdsAll(values), readKey);
}

void MacroSnapshots::fromVar(ModuleSnapshot& snapshot, const juce::var& item) {
    if (const auto* members = item.getProperty(kMembersKey, {}).getDynamicObject())
        for (const auto& [uuid, held] : members->getProperties())
            snapshot.members[uuid.toString()] = {fromObject(held.getProperty(kValuesKey, {})),
                                                 fromObject(held.getProperty(kPluginKey, {}))};
}

void MacroSnapshots::membersFromVar(const juce::var& stored) {
    std::map<juce::String, juce::String> sparse;
    if (const auto* items = stored.getProperty(kItemsKey, {}).getArray(); items != nullptr && items->size() == 1)
        if (const auto* members = (*items)[0].getProperty(kMembersKey, {}).getDynamicObject())
            for (const auto& [uuid, held] : members->getProperties())
                if (held.hasProperty(HostedSnapshots::kWholeKey) || held.hasProperty(kPluginKey))
                    sparse[uuid.toString()] = held.getProperty(HostedSnapshots::kWholeKey, {}).toString();
    // The plugin is still where the present one was stored. An undo step may put the same one back twice.
    if (sparse != sparse_)
        completeLones();
    std::vector<juce::String> uuids;
    if (const auto* list = stored.getProperty(kMembersKey, {}).getArray())
        for (const auto& uuid : *list)
            if (uuid.toString().isNotEmpty() && std::find(uuids.begin(), uuids.end(), uuid.toString()) == uuids.end())
                uuids.push_back(uuid.toString());
    setMembers(uuids);
    sparse_ = std::move(sparse);
    leftOut_.clear();
    if (const auto* names = stored.getProperty(kLeftOutKey, {}).getArray())
        for (const auto& id : *names)
            if (std::find(uuids.begin(), uuids.end(), memberOf(id.toString())) != uuids.end())
                leftOut_.addIfNotAlreadyThere(id.toString());
    leftOut_.sort(false);
}

juce::var MacroSnapshots::withRenamedMembers(const juce::var& stored,
                                             const std::function<juce::String(const juce::String&)>& rename) {
    auto out = stored.clone();
    auto* root = out.getDynamicObject();
    if (root == nullptr)
        return out;
    juce::Array<juce::var> members;
    if (const auto* list = root->getProperty(kMembersKey).getArray())
        for (const auto& uuid : *list)
            if (const auto now = rename(uuid.toString()); now.isNotEmpty())
                members.add(now);
    root->setProperty(kMembersKey, members);
    for (const auto* key : {kKeptOutKey, kLeftOutKey})
        if (const auto* ids = root->getProperty(key).getArray()) {
            juce::Array<juce::var> renamed;
            for (const auto& id : *ids)
                if (const auto now = rename(memberOf(id.toString())); now.isNotEmpty())
                    renamed.add(keptOutId(now, paramOf(id.toString())));
            root->setProperty(key, renamed);
        }
    if (auto* items = root->getProperty(kItemsKey).getArray())
        for (auto& item : *items) {
            const auto held = item.getProperty(kMembersKey, {});
            auto* renamed = new juce::DynamicObject();
            if (const auto* values = held.getDynamicObject())
                for (const auto& [uuid, value] : values->getProperties())
                    if (const auto now = rename(uuid.toString()); now.isNotEmpty())
                        renamed->setProperty(now, value);
            if (auto* object = item.getDynamicObject())
                object->setProperty(kMembersKey, juce::var(renamed));
            else
                delete renamed;
        }
    return out;
}

} // namespace synth
