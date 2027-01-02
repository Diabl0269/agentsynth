#include "HostedSnapshots.h"
#include "Modules/Snapshots/RestingValue.h"

#include "Modules/Shapes/MorphShapes.h"
#include "Plugin/Hosting/HostedParameterId.h"
#include <algorithm>

namespace synth {

namespace {
constexpr int kMaxSteps = 32; // a parameter with this many positions or fewer is a switch, not a sweep

bool isStepped(const juce::AudioProcessorParameter& param) {
    return param.isBoolean() || param.isDiscrete() || param.getNumSteps() <= kMaxSteps;
}

juce::String hashOf(const void* data, size_t size) { // FNV-1a
    juce::uint64 hash = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < size; ++i)
        hash = (hash ^ static_cast<const juce::uint8*>(data)[i]) * 0x100000001b3ull;
    return juce::String::toHexString((juce::int64)hash);
}
} // namespace

HostedSnapshots::HostedSnapshots(ModuleSnapshots& owner, ModSlotBase modSlotBase)
    : owner_(owner)
    , modSlotBase_(std::move(modSlotBase)) {}

HostedSnapshots::~HostedSnapshots() { jassert(instance_ == nullptr); }

//==============================================================================
// The plugin's parameters
//==============================================================================

// Read only once a snapshot is wanted: asking a plugin with thousands of parameters for every id is not free. The
// bypass parameter is left out like a built-in's own switch, and one the plugin does not let a host automate may not be
// written from the audio thread.
void HostedSnapshots::readParameters() {
    const auto& live = instance_->getParameters();
    const auto* bypass = instance_->getBypassParameter();
    params_.clear();
    indexOfId_.clear();
    for (auto* param : live) {
        Param p{param, hostedParameterId(*param), param != bypass && param->isAutomatable(), isStepped(*param)};
        p.stored = indexOfId_.emplace(p.id, (int)params_.size()).second && p.stored;
        params_.push_back(std::move(p));
    }
    reported_ = std::make_unique<Reported[]>(params_.size());
    readValues();
}

void HostedSnapshots::readValues() {
    ownValue_.resize(params_.size());
    for (size_t i = 0; i < params_.size(); ++i)
        ownValue_[i] = juce::jlimit(0.0f, 1.0f, params_[i].live->getValue());
}

// A parameter keeps its listener list under a lock, so once removeListener returns no callback is still running.
void HostedSnapshots::listen(bool on) {
    if (on == listening_)
        return;
    if (on && params_.empty())
        readParameters();
    else if (on)
        readValues();
    listening_ = on;
    for (auto& p : params_)
        on ? p.live->addListener(this) : p.live->removeListener(this);
}

int HostedSnapshots::indexOf(const juce::String& id) const {
    const auto found = indexOfId_.find(id);
    return found != indexOfId_.end() ? found->second : -1;
}

int HostedSnapshots::indexOf(const juce::AudioProcessorParameter& param) const {
    const int index = param.getParameterIndex();
    return index >= 0 && index < (int)params_.size() && params_[(size_t)index].live == &param ? index : -1;
}

float HostedSnapshots::ownValue(int index) const {
    if (const auto* other = sibling())
        if (const auto resting = other->restingValue(params_[(size_t)index].id))
            return *resting;
    if (instance_ != nullptr)
        if (const auto* base = modSlotBase_(index))
            if (const float value = base->load(std::memory_order_relaxed); value >= 0.0f)
                return value;
    return ownValue_[(size_t)index];
}

// Told to the card and noted for the audio thread, which may still write one blend over it (HostedSnapshotBlend::
// adoptTable). A modulated parameter gets it through its slot, or the cable's motion would be taken for its base.
void HostedSnapshots::place(int index, float value) {
    const auto& p = params_[(size_t)index];
    ownValue_[(size_t)index] = value;
    slotFor(p.id).noteValue(value);
    if (auto* base = modSlotBase_(index)) {
        base->store(value, std::memory_order_relaxed);
        return;
    }
    const ModuleSnapshots::ScopedRestore restore(&owner_.own());
    p.live->setValueNotifyingHost(value);
}

HostedSlot& HostedSnapshots::slotFor(const juce::String& id) {
    auto& slot = slots_[id];
    if (slot == nullptr)
        slot = std::make_unique<HostedSlot>();
    return *slot;
}

const HostedSlot* HostedSnapshots::findSlot(const juce::String& id) const {
    const auto found = slots_.find(id);
    return found != slots_.end() ? found->second.get() : nullptr;
}

void HostedSnapshots::bindSelf(juce::AudioPluginInstance& instance) {
    unbindSelf();
    instance_ = &instance;
    ++binding_;
    asStored_.reset();
    params_.clear();
    startSettling();
    if (owner_.list_.empty() && owed_.empty() && !watching_)
        return;
    readParameters();
    if (watching_)
        listen(true);
    if (!owner_.list_.empty()) {
        listen(true);
        auto list = owner_.list_;
        exact_ = true;
        prepareList(list);
        exact_ = false;
        owner_.list_ = std::move(list);
        owner_.publish();
        placeResting();
    }
    for (const auto& [id, value] : std::exchange(owed_, {}))
        if (const int index = indexOf(id); index >= 0 && !drives(id))
            place(index, value);
}

// The parameters' last values stay, so a snapshot can still be taken and saved while the plugin sleeps.
void HostedSnapshots::unbindSelf() {
    if (instance_ == nullptr)
        return;
    collectEdits();
    for (size_t i = 0; i < ownValue_.size(); ++i)
        ownValue_[i] = ownValue((int)i);
    if (listening_)
        listen(false);
    stopTimer();
    for (auto& p : params_)
        if (p.live != nullptr) {
            setDriver(*p.live, nullptr);
            p.live = nullptr;
        }
    for (auto& [id, slot] : slots_)
        slot->setHandDown(false);
    instance_ = nullptr;
    sendTable();
    ++binding_;
}

void HostedSnapshots::forgetPlugin() {
    owed_.clear();
    if (instance_ != nullptr || listening_)
        return;
    params_.clear();
    ownValue_.clear();
    indexOfId_.clear();
}

void HostedSnapshots::noteOwnValue(int parameterIndex, float value) {
    if (parameterIndex >= 0 && parameterIndex < (int)ownValue_.size())
        ownValue_[(size_t)parameterIndex] = value;
    if (auto* share = shareHalf())
        share->noteOwnValue(parameterIndex, value);
}

//==============================================================================
// What differs between the snapshots
//==============================================================================

int HostedSnapshots::differingIndex(const juce::String& id) const {
    const auto found = std::lower_bound(ids_.begin(), ids_.end(), id);
    return found != ids_.end() && *found == id ? (int)(found - ids_.begin()) : -1;
}

bool HostedSnapshots::drives(const juce::String& paramId) const {
    return differingIndex(paramId) >= 0 && !keptOut_.contains(paramId);
}

const std::vector<float>& HostedSnapshots::restingValues() const {
    const auto ring = owner_.restingRing();
    const bool threeD = owner_.is3D();
    if (!restingValid_ || ring != restingRing_ || threeD != restingThreeD_) {
        resting_.assign(ids_.size(), 0.0f);
        if (!ids_.empty())
            blendSnapshots(core_, ring, threeD, resting_.data());
        restingRing_ = ring;
        restingThreeD_ = threeD;
        restingValid_ = true;
    }
    return resting_;
}

std::optional<float> HostedSnapshots::restingValue(const juce::String& paramId) const {
    if (!drives(paramId))
        return {};
    return restingValues()[(size_t)differingIndex(paramId)];
}

std::optional<float> HostedSnapshots::shownValue(const juce::String& paramId) const {
    if (const auto* slot = findSlot(paramId); slot != nullptr && drives(paramId) && slot->handDown.load())
        return slot->noted.load();
    return restingValue(paramId);
}

std::optional<float> HostedSnapshots::restingValue(const juce::AudioProcessorParameter& param) const {
    const int index = indexOf(param);
    return index >= 0 ? restingValue(params_[(size_t)index].id) : std::nullopt;
}

bool HostedSnapshots::isHandOn(const juce::AudioProcessorParameter& param) const {
    const int index = indexOf(param);
    const auto* slot = index >= 0 ? findSlot(params_[(size_t)index].id) : nullptr;
    return slot != nullptr && slot->handDown.load(std::memory_order_relaxed);
}

float HostedSnapshots::heldValue(const juce::AudioProcessorParameter& param) const {
    const int index = indexOf(param);
    const auto* slot = index >= 0 ? findSlot(params_[(size_t)index].id) : nullptr;
    return slot != nullptr ? slot->noted.load(std::memory_order_relaxed) : param.getValue();
}

bool HostedSnapshots::isAnyHandOn() const {
    return std::any_of(slots_.begin(), slots_.end(),
                       [](const auto& slot) { return slot.second->handDown.load(std::memory_order_relaxed); });
}

float HostedSnapshots::playedValue(const juce::AudioProcessorParameter& param) const {
    if (const auto* base = modSlotBase_(param.getParameterIndex()))
        if (const float value = base->load(std::memory_order_relaxed); value >= 0.0f)
            return value;
    return param.getValue();
}

// Any parameter of the instance, driven or not: a lane is bound once, and its parameter may start to differ later.
std::atomic<bool>* HostedSnapshots::laneStampFor(const juce::AudioProcessorParameter& param) {
    const int index = param.getParameterIndex();
    if (instance_ == nullptr || index < 0 || index >= instance_->getParameters().size() ||
        instance_->getParameters()[index] != &param)
        return nullptr;
    return &slotFor(hostedParameterId(param)).laneWrote;
}

SnapshotIdValues HostedSnapshots::capture() {
    if (instance_ != nullptr && params_.empty())
        readParameters();
    else if (instance_ != nullptr && !listening_)
        readValues();
    collectEdits();
    SnapshotIdValues out;
    for (size_t i = 0; i < params_.size(); ++i)
        if (const auto& p = params_[i]; p.stored) {
            const auto shown = siblingDrives(p.id) ? sibling()->shownValue(p.id) : shownValue(p.id);
            out.set(p.id, shown.value_or(ownValue((int)i)));
        }
    for (const auto& id : ids_)
        if (const auto resting = restingValue(id); resting.has_value() && out.find(id) == nullptr)
            out.set(id, *resting);
    return out;
}

// The values a snapshot read back from storage leaves out are the plugin's own.
void HostedSnapshots::fillOne(ModuleSnapshot& snapshot) {
    const bool isTheStoredOne =
        sparse_ && sparseKey_.isNotEmpty() && owner_.list_.size() == 1 && snapshot.plugin == owner_.list_[0].plugin;
    fillIn(snapshot.plugin, /*whenKnown*/ false);
    sparse_ = params_.empty();
    if (sparse_)
        return;
    fillFrom_ = {};
    if (isTheStoredOne)
        rememberWhole(sparseKey_, snapshot.plugin);
    sparseKey_.clear();
}

bool HostedSnapshots::fillIn(SnapshotIdValues& values, bool whenKnown) {
    const bool waits = whenKnown && isSettling();
    bool all = true;
    for (size_t i = 0; i < params_.size(); ++i) {
        const auto& p = params_[i];
        if (!p.stored || values.find(p.id) != nullptr)
            continue;
        if (waits && !drives(p.id) && !siblingDrives(p.id)) {
            all = false;
            continue;
        }
        const auto* before = fillFrom_.find(p.id);
        values.set(p.id, before != nullptr ? *before : restingValue(p.id).value_or(ownValue((int)i)));
    }
    return all;
}

// Before a list replaces the present one: a lone snapshot that is still sparse is completed while the plugin is where
// it was stored, so it can come back; and a lone one that comes back gets the values it had.
void HostedSnapshots::completeStored(bool restoring, List& list) {
    if (sparse_ && !exact_ && owner_.list_.size() == 1 && !params_.empty()) {
        const bool same = list.size() == 1 && list[0].plugin == owner_.list_[0].plugin;
        fillOne(owner_.list_[0]);
        if (same && !restoring)
            list[0].plugin = owner_.list_[0].plugin;
    }
    if (!restoring)
        return;
    sparseKey_ = std::exchange(restoringKey_, {});
    const auto whole = wholeSnapshots_.find(sparseKey_);
    cameWhole_ = list.size() == 1 && whole != wholeSnapshots_.end();
    if (!cameWhole_)
        return;
    list[0].plugin = whole->second;
    sparseKey_.clear();
}

// Leaves every snapshot with the same ids: those that differ, at most kMaxDriven. One that a snapshot lacks was equal
// in all of them when it was made, so its value there is where the parameter rests now.
void HostedSnapshots::fillAndTrim(List& list) {
    std::set<juce::String> all;
    for (const auto& s : list)
        for (const auto& [id, value] : s.plugin.all())
            all.insert(id);
    std::vector<juce::String> differ;
    for (const auto& id : all) {
        const int index = indexOf(id);
        std::optional<float> rest = restingValue(id);
        if (!rest.has_value() && index >= 0)
            rest = ownValue(index);
        for (auto& s : list) {
            if (s.plugin.find(id) != nullptr)
                continue;
            const auto old =
                std::find_if(owner_.list_.begin(), owner_.list_.end(), [&s](const auto& o) { return o.id == s.id; });
            const auto* before = old != owner_.list_.end() ? old->plugin.find(id) : nullptr;
            if (before != nullptr || rest.has_value())
                s.plugin.set(id, before != nullptr ? *before : *rest);
        }
        const auto* first = list.front().plugin.find(id);
        const bool same = std::all_of(list.begin(), list.end(), [&](const auto& s) {
            const auto* value = s.plugin.find(id);
            return (value == nullptr) == (first == nullptr) && (value == nullptr || *value == *first);
        });
        if (same || (index >= 0 && !params_[(size_t)index].stored))
            for (auto& s : list)
                s.plugin.erase(id);
        else
            differ.push_back(id);
    }
    if ((int)differ.size() > kMaxDriven) {
        const auto rank = [this](const juce::String& id) {
            const int index = indexOf(id);
            return std::pair{differingIndex(id) >= 0 ? 0 : 1, index >= 0 ? index : std::numeric_limits<int>::max()};
        };
        std::stable_sort(differ.begin(), differ.end(),
                         [&rank](const auto& a, const auto& b) { return rank(a) < rank(b); });
        for (size_t i = kMaxDriven; i < differ.size(); ++i) {
            leftOut_.insert(differ[i]);
            for (auto& s : list)
                s.plugin.erase(differ[i]);
        }
        differ.resize(kMaxDriven);
    }
    for (const auto& id : differ)
        leftOut_.erase(id);
}

// From ModuleSnapshots::setList, before the lists are compared.
void HostedSnapshots::prepareList(List& list) {
    if (instance_ != nullptr && !list.empty())
        listen(true);
    collectEdits();
    if (list.size() >= 2 && !exact_)
        completeMacroLones(); // the ring is about to move what they left out
    const bool restoring = std::exchange(restoring_, false);
    completeStored(restoring, list);
    if (restoring) {
        asStored_ = list;
        fillFrom_ = {};
        if (list.size() == 1)
            for (const auto& old : owner_.list_)
                if (old.id == list[0].id)
                    fillFrom_ = old.plugin;
        overlayWindowEdits(list);
    } else if (!exact_) {
        asStored_.reset();
    }
    const bool stored = restoring || exact_;
    if (list.size() >= 2) {
        fillAndTrim(list);
        sparse_ = false;
    } else if (list.size() == 1 && !stored) {
        fillOne(list[0]);
    } else if (list.size() == 1 && (restoring || asStored_.has_value())) {
        sparse_ = !cameWhole_;
    }
    if (!stored)
        followList(list, /*takeItsValues*/ false);
}

void HostedSnapshots::rememberResting() {
    restingBefore_.emplace();
    const auto& resting = restingValues();
    for (size_t p = 0; p < ids_.size(); ++p)
        if (core_.keptOut[p] == 0)
            restingBefore_->emplace(ids_[p], resting[p]);
}

// From ModuleSnapshots::publish, after any change. A parameter the snapshots no longer move keeps the value it rested
// at. That is noted before the audio thread learns of the change and written after.
void HostedSnapshots::publish() {
    if (!restingBefore_.has_value())
        rememberResting();
    const auto before = *std::exchange(restingBefore_, std::nullopt);

    const auto& list = owner_.list_;
    std::set<juce::String> ids;
    if (blends())
        for (const auto& s : list)
            for (const auto& [id, value] : s.plugin.all())
                ids.insert(id);
    ids_.assign(ids.begin(), ids.end());
    core_ = {};
    numDriven_ = 0;
    for (const auto& id : ids_) {
        const int index = indexOf(id);
        core_.stepped.push_back(index >= 0 && params_[(size_t)index].stepped ? 1 : 0);
        core_.keptOut.push_back(keptOut_.contains(id) ? 1 : 0);
        numDriven_ += core_.keptOut.back() == 0 ? 1 : 0;
    }
    if (!ids_.empty())
        for (const auto& s : list) {
            core_.xs.push_back(s.position[0]);
            core_.ys.push_back(s.position[1]);
            core_.zs.push_back(s.position[2]);
            for (const auto& id : ids_) {
                const auto* value = s.plugin.find(id);
                for (size_t other = 0; value == nullptr && other < list.size(); ++other)
                    value = list[other].plugin.find(id);
                core_.values.push_back(*value);
            }
        }
    restingValid_ = false;

    std::vector<std::pair<juce::String, float>> leaving;
    for (const auto& [id, value] : before)
        if (!drives(id)) {
            const int index = indexOf(id);
            // With the plugin's own state just put back, that has the value it left the blend with.
            const float leftAt = exact_ && instance_ != nullptr && index >= 0 ? ownValue(index) : value;
            leaving.emplace_back(id, leftAt);
            slotFor(id).noteValue(leftAt);
        }
    if (!leaving.empty())
        ++changes_;
    if (instance_ != nullptr)
        for (const auto& p : params_) {
            if (drives(p.id))
                setDriver(*p.live, &owner_);
            else if (before.contains(p.id))
                setDriver(*p.live, nullptr);
        }
    sendTable();
    for (const auto& [id, value] : leaving) {
        if (const int index = indexOf(id); instance_ != nullptr && index >= 0)
            place(index, value);
        else if (instance_ == nullptr)
            owed_[id] = value;
    }

    if (!needsTimer())
        stopTimer();
    else if (!isTimerRunning())
        startTimerHz(kCollectHz);
    if (list.empty() && listening_ && !watching_)
        listen(false);
}

void HostedSnapshots::sendTable() {
    const bool any = isDriving();
    if (!any && !audioHasTable_)
        return;
    auto table = std::make_unique<HostedSnapshotTable>();
    table->instance = instance_;
    table->binding = binding_;
    if (any) {
        table->core = core_;
        table->core.ring = owner_.macroRing();
        for (size_t p = 0; p < ids_.size(); ++p) {
            const int index = indexOf(ids_[p]);
            table->slots.push_back(&slotFor(ids_[p]));
            table->params.push_back(juce::jmax(0, index));
            if (index < 0)
                table->core.keptOut[p] = 1; // this version of the plugin does not have it
            else
                table->byParam.emplace_back(index, (int)p);
        }
        std::sort(table->byParam.begin(), table->byParam.end());
    }
    audioHasTable_ = any;
    blend_.publish(std::move(table));
}

void HostedSnapshots::placeResting() {
    if (instance_ == nullptr)
        return;
    const auto resting = restingValues();
    for (size_t p = 0; p < ids_.size(); ++p)
        if (const int index = indexOf(ids_[p]); index >= 0 && core_.keptOut[p] == 0) {
            place(index, resting[p]);
            slotFor(ids_[p]).reassert.store(true, std::memory_order_release);
        }
}

void HostedSnapshots::prepare(double sampleRate) {
    blend_.prepare(sampleRate);
    if (!isDriving())
        return;
    const auto& resting = restingValues();
    for (size_t p = 0; p < ids_.size(); ++p) {
        const int index = indexOf(ids_[p]);
        if (index < 0 || core_.keptOut[p] != 0)
            continue;
        if (auto* base = modSlotBase_(index))
            base->store(resting[p], std::memory_order_relaxed);
        else
            params_[(size_t)index].live->setValue(resting[p]);
    }
}

juce::StringArray HostedSnapshots::keptOut() const {
    juce::StringArray out;
    for (const auto& id : keptOut_)
        out.add(id);
    return out;
}

void HostedSnapshots::setKeptOut(const juce::StringArray& paramIds) {
    std::set<juce::String> next;
    if (!owner_.list_.empty())
        for (const auto& id : paramIds)
            if (id.isNotEmpty())
                next.insert(id);
    if (next == keptOut_)
        return;
    rememberResting();
    keptOut_ = std::move(next);
    owner_.publish();
}

juce::StringArray HostedSnapshots::leftOut() const {
    juce::StringArray out;
    for (const auto& id : leftOut_)
        out.add(id);
    return out;
}

void HostedSnapshots::forgetChoices() {
    keptOut_.clear();
    leftOut_.clear();
    windowEdits_.clear();
    fillFrom_ = {};
    sparse_ = false;
}

//==============================================================================
// Storage
//==============================================================================

// Two snapshots or more hold only what differs already. A lone one is written as what differs from the plugin's own
// values, which the plugin's own state keeps.
std::vector<std::pair<juce::String, float>> HostedSnapshots::storedValues(const SnapshotIdValues& values, bool alone,
                                                                          juce::StringArray* overCap) const {
    std::vector<std::pair<juce::String, float>> out;
    for (const auto& [id, value] : values.all()) {
        if (const int index = indexOf(id); alone && index >= 0 && restingValue(id).value_or(ownValue(index)) == value)
            continue;
        if ((int)out.size() < kMaxDriven)
            out.emplace_back(id, value);
        else if (overCap != nullptr)
            overCap->add(id);
    }
    return out;
}

juce::var HostedSnapshots::valuesToVar(const ModuleSnapshot& snapshot) const {
    auto* values = new juce::DynamicObject();
    for (const auto& [id, value] : storedValues(snapshot.plugin, owner_.list_.size() == 1, nullptr))
        values->setProperty(id, (double)value);
    return juce::var(values);
}

SnapshotIdValues HostedSnapshots::valuesFromVar(const juce::var& v) {
    SnapshotIdValues out;
    if (const auto* object = v.getDynamicObject())
        for (const auto& property : object->getProperties())
            if (morph::isFiniteNumber(property.value) && (int)out.all().size() < kMaxDriven)
                out.set(property.name.toString(), juce::jlimit(0.0f, 1.0f, (float)(double)property.value));
    return out;
}

void HostedSnapshots::leftOutToVar(juce::DynamicObject& root) const {
    auto names = leftOut();
    if (owner_.list_.size() == 1)
        storedValues(owner_.list_[0].plugin, true, &names);
    names.removeDuplicates(false);
    if (names.isEmpty())
        return;
    names.sort(false);
    juce::Array<juce::var> ids;
    for (int i = 0; i < juce::jmin(kMaxLeftOutStored, names.size()); ++i)
        ids.add(names[i]);
    root.setProperty(kLeftOutKey, ids);
}

void HostedSnapshots::wholeKeyToVar(juce::DynamicObject& root) {
    if (owner_.list_.size() != 1)
        return;
    if (const auto key = wholeKeyFor(owner_.list_[0].plugin, sparse_, sparseKey_); key.isNotEmpty())
        root.setProperty(kWholeKey, key);
}

// The key names the values, so a snapshot that has not changed is stored the same every time.
juce::String HostedSnapshots::wholeKeyFor(const SnapshotIdValues& values, bool sparse, const juce::String& readKey) {
    const auto known =
        std::find_if(wholeSnapshots_.begin(), wholeSnapshots_.end(), [&](const auto& w) { return w.second == values; });
    if (known != wholeSnapshots_.end())
        return known->first;
    if (sparse)
        return readKey;
    juce::MemoryOutputStream bytes;
    for (const auto& [id, value] : values.all()) {
        bytes.writeString(id);
        bytes.writeFloat(value);
    }
    return wholeSnapshots_.emplace(hashOf(bytes.getData(), bytes.getDataSize()), values).first->first;
}

const SnapshotIdValues* HostedSnapshots::wholeOf(const juce::String& key) const {
    const auto found = wholeSnapshots_.find(key);
    return found != wholeSnapshots_.end() ? &found->second : nullptr;
}

void HostedSnapshots::rememberWhole(const juce::String& key, const SnapshotIdValues& values) {
    if (key.isNotEmpty())
        wholeSnapshots_.emplace(key, values);
}

void HostedSnapshots::beginRestore(const juce::var& stored) {
    juce::StringArray names;
    if (const auto* ids = stored.getProperty(kLeftOutKey, {}).getArray())
        for (int i = 0; i < juce::jmin(kMaxLeftOutStored, ids->size()); ++i)
            names.add((*ids)[i].toString());
    beginRestore(names);
    restoringKey_ = stored.getProperty(kWholeKey, {}).toString();
}

void HostedSnapshots::beginRestore(const juce::StringArray& leftOut) {
    collectEdits();
    restoring_ = true;
    leftOut_ = {leftOut.begin(), leftOut.end()};
    leftOut_.erase(juce::String());
    restoringKey_.clear();
}

// The step that is undone or redone holds the plugin's state as well, so its snapshots are taken as they were stored.
void HostedSnapshots::stateRestoredSelf() {
    const ModuleSnapshots::ScopedRestore restore(&owner_.own());
    if (listening_)
        readValues();
    for (size_t i = 0; listening_ && i < params_.size(); ++i)
        reported_[i].moved.store(false, std::memory_order_relaxed);
    programChanged_.store(false, std::memory_order_relaxed);
    ++changes_;
    startSettling();
    fillFrom_ = {};
    if (asStored_.has_value()) {
        auto list = *std::exchange(asStored_, std::nullopt);
        followList(list, /*takeItsValues*/ true);
        exact_ = true;
        if (list.size() == 1)
            sparse_ = !cameWhole_;
        owner_.takeHostedList(std::move(list));
        exact_ = false;
    } else if (owner_.shareOf_ != nullptr) {
        windowEdits_.clear(); // the macro's node is restored after this one, and its list is the one stored beside it
    }
    dropHolds();
    placeResting();
}

HostedSnapshots::StateStamp HostedSnapshots::stateStamp() {
    collectEdits();
    StateStamp stamp{binding_, blend_.writes(), changes_};
    if (auto* other = sibling()) {
        other->collectEdits();
        stamp.writes += other->blend_.writes();
        stamp.changes += other->changes_;
    }
    return stamp;
}

bool HostedSnapshots::onlyBlendMovedSince(const StateStamp& stamp) {
    const auto now = stateStamp();
    return isAnyDriving() && stamp.binding == now.binding && stamp.changes == now.changes && stamp.writes != now.writes;
}

} // namespace synth
