#include "ModuleSnapshots.h"
#include "RestingValue.h"

#include "HostedSnapshots.h"
#include "MacroSnapshots.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/ModTargetList.h"
#include "Modules/ModuleBase.h"
#include "Modules/Shapes/MorphPerNote.h"
#include "Modules/Shapes/MorphShapes.h"
#include "SnapshotVoices.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>

namespace synth {

static_assert(kSnapJacks == kSnapAxes);

namespace {

// Never blended: switches and levels of the module as a whole, and parameters whose change alters the latency or the
// channel layout, which the audio thread may not do.
constexpr const char* kNeverBlended[] = {"bypassed", "muted",  "level",        "outputLevel",
                                         "poly",     "dualIO", "oversampling", "importMode"};

// An EQ band's On switch also claims or frees its slot. A Drum Kit group knob writes every pad of its group, so
// blending it would fight the pads' own values, which are stored.
bool neverBlendsIn(ModuleType type, const juce::String& id) {
    if (type == ModuleType::ParametricEQ)
        return id.startsWith("band") && id.endsWith("On");
    if (type == ModuleType::DrumKit)
        return !DrumKitModule::isPadParamId(id) && id != DrumKitModule::kFollowSongKeyId &&
               id != DrumKitModule::kClipDensityId && id != DrumKitModule::kClipVariationId;
    return false;
}

bool neverBlends(const juce::String& id) {
    if (isSnapParamId(id))
        return true;
    for (const auto* never : kNeverBlended)
        if (id == never)
            return true;
    return false;
}

float unitOr(const juce::var& v, float fallback) {
    return morph::isFiniteNumber(v) ? juce::jlimit(0.0f, 1.0f, (float)(double)v) : fallback;
}

// Which snapshots drive a parameter, for the many readers that hold only the parameter. It lists the modules that have
// snapshots now, so a project without any costs one relaxed load per read. Locked because an offline render may build
// and drop its own modules on another thread; the audio thread never comes here.
struct DrivenParameters {
    juce::CriticalSection lock;
    std::map<const juce::AudioProcessorParameter*, const ModuleSnapshots*> owners;
    std::atomic<int> count{0};
};

DrivenParameters& drivenParameters() {
    static DrivenParameters all;
    return all;
}

} // namespace

void HostedSnapshots::setDriver(const juce::AudioProcessorParameter& param, const ModuleSnapshots* driver) {
    auto& all = drivenParameters();
    const juce::ScopedLock sl(all.lock);
    if (driver != nullptr)
        all.owners[&param] = driver;
    else
        all.owners.erase(&param);
    all.count.store((int)all.owners.size(), std::memory_order_relaxed);
}

namespace {

const ModuleSnapshots* driverOf(const juce::AudioProcessorParameter& param) {
    auto& all = drivenParameters();
    if (all.count.load(std::memory_order_relaxed) == 0)
        return nullptr;
    const juce::ScopedLock sl(all.lock);
    const auto found = all.owners.find(&param);
    return found != all.owners.end() ? found->second : nullptr;
}

std::vector<juce::RangedAudioParameter*> storedParams(juce::AudioProcessor& module, ModuleType type) {
    std::vector<juce::RangedAudioParameter*> out;
    for (auto* param : module.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param);
            ranged != nullptr && !neverBlends(ranged->paramID) && !neverBlendsIn(type, ranged->paramID))
            out.push_back(ranged);
    return out;
}

std::vector<juce::RangedAudioParameter*> withSnapAxes(std::vector<juce::RangedAudioParameter*> params,
                                                      const SnapshotBlend::Controls& controls) {
    params.insert(params.end(), {controls.x, controls.y, controls.z});
    return params;
}

// By hand's keys after the list changed: each stays on its snapshot, by id, and one whose snapshot went is unassigned.
void followSnapshots(std::array<int8_t, MorphPerNote::kNumKeys>& keys, const std::vector<ModuleSnapshot>& before,
                     const std::vector<ModuleSnapshot>& now) {
    for (auto& key : keys) {
        if (key < 0)
            continue;
        const int id = key < (int)before.size() ? before[(size_t)key].id : 0;
        const auto found = std::find_if(now.begin(), now.end(), [id](const auto& s) { return s.id == id; });
        key = id != 0 && found != now.end() ? (int8_t)(found - now.begin()) : MorphPerNote::kUnassigned;
    }
}

} // namespace

// Pinned: a saved cable names its channel by number. Each is the first free one above the module's widest side at the
// time it opted in; never derive one from another or from the bus width.
std::optional<std::array<int, kSnapAxes>> snapshotChannelsFor(ModuleType type) {
    switch (type) {
    case ModuleType::Noise:
        return std::array<int, kSnapAxes>{10, 11, 12};
    case ModuleType::Distortion:
        return std::array<int, kSnapAxes>{6, 7, 8};
    case ModuleType::Delay:
        return std::array<int, kSnapAxes>{7, 8, 9};
    case ModuleType::Chorus:
        return std::array<int, kSnapAxes>{9, 10, 11};
    case ModuleType::Phaser:
        return std::array<int, kSnapAxes>{9, 10, 11};
    case ModuleType::Flanger:
        return std::array<int, kSnapAxes>{9, 10, 11};
    case ModuleType::Filter:
        return std::array<int, kSnapAxes>{39, 40, 41};
    case ModuleType::Oscillator:
        return std::array<int, kSnapAxes>{31, 32, 33};
    case ModuleType::Wavetable:
        return std::array<int, kSnapAxes>{33, 34, 35};
    case ModuleType::VCA:
        return std::array<int, kSnapAxes>{25, 26, 27};
    case ModuleType::ADSR:
        return std::array<int, kSnapAxes>{16, 17, 18};
    case ModuleType::Reverb:
        return std::array<int, kSnapAxes>{10, 11, 12};
    case ModuleType::Compressor:
        return std::array<int, kSnapAxes>{12, 13, 14};
    case ModuleType::Limiter:
        return std::array<int, kSnapAxes>{7, 8, 9};
    case ModuleType::Gate:
        return std::array<int, kSnapAxes>{12, 13, 14};
    case ModuleType::Bitcrusher:
        return std::array<int, kSnapAxes>{8, 9, 10};
    case ModuleType::PitchShifter:
        return std::array<int, kSnapAxes>{10, 11, 12};
    case ModuleType::RingModulator:
        return std::array<int, kSnapAxes>{7, 8, 9};
    case ModuleType::MultibandCompressor:
        return std::array<int, kSnapAxes>{14, 15, 16};
    case ModuleType::ParametricEQ:
        return std::array<int, kSnapAxes>{93, 94, 95};
    case ModuleType::Math:
        return std::array<int, kSnapAxes>{5, 6, 7};
    case ModuleType::Comparator:
        return std::array<int, kSnapAxes>{2, 3, 4};
    case ModuleType::SampleHold:
        return std::array<int, kSnapAxes>{7, 8, 9};
    case ModuleType::EnvelopeFollower:
        return std::array<int, kSnapAxes>{4, 5, 6};
    case ModuleType::LFO:
        return std::array<int, kSnapAxes>{11, 12, 13};
    case ModuleType::Sampler:
        return std::array<int, kSnapAxes>{24, 25, 26};
    case ModuleType::Pluck:
        return std::array<int, kSnapAxes>{12, 13, 14};
    case ModuleType::Mallet:
        return std::array<int, kSnapAxes>{11, 12, 13};
    case ModuleType::DrumKit:
        return std::array<int, kSnapAxes>{57, 58, 59};
    case ModuleType::HostedPlugin:
        return std::array<int, kSnapAxes>{64, 65, 66};
    case ModuleType::MacroSnapshots:
        return std::array<int, kSnapAxes>{0, 1, 2};
    default:
        return {};
    }
}

// Pinned like the Snap channels. A Pitch input these modules have only for snapshots follows their Snap channels.
std::optional<SnapshotVoicePorts> snapshotVoicePortsFor(ModuleType type) {
    switch (type) {
    case ModuleType::Noise:
        return SnapshotVoicePorts{.pitch = 13, .addsPitchInput = true};
    case ModuleType::Filter:
        return SnapshotVoicePorts{.pitch = 19, .audio = 0, .audioRight = 11};
    case ModuleType::Oscillator:
        return SnapshotVoicePorts{.pitch = 0, .gate = 20};
    case ModuleType::Wavetable:
        return SnapshotVoicePorts{.pitch = 0, .gate = 23};
    case ModuleType::VCA:
        return SnapshotVoicePorts{.pitch = 28, .gate = 8, .audio = 0, .audioRight = 16, .addsPitchInput = true};
    case ModuleType::ADSR:
        return SnapshotVoicePorts{.pitch = 19, .gate = 0, .addsPitchInput = true};
    default:
        return {};
    }
}

bool snapshotNotesNeedPitch(ModuleType type, const MorphPerNote& perNote) {
    const auto ports = snapshotVoicePortsFor(type);
    if (!ports || perNote.mode == MorphPerNote::Mode::Off)
        return false;
    return perNote.mode != MorphPerNote::Mode::Random || (ports->gate < 0 && ports->audio < 0);
}

bool isSnapParamId(const juce::String& paramId) {
    if (!paramId.startsWith("snap"))
        return false;
    for (const auto* id : kSnapParamIds)
        if (paramId == id)
            return true;
    return paramId == kSnap3DParamId;
}

ModuleSnapshots::ModuleSnapshots(juce::AudioProcessor& module, ModuleType type, const SnapshotBlend::Controls& controls,
                                 const std::array<int, kSnapAxes>& channels,
                                 const std::optional<SnapshotVoicePorts>& voices)
    : params_(storedParams(module, type))
    , slotOfParameter_((size_t)module.getParameters().size(), -1)
    , controls_(controls)
    , channels_(channels)
    , keptOut_(params_.size(), 0)
    , perNote_(std::make_shared<const MorphPerNote>())
    , blend_(params_, controls)
    , module_(module) {
    listen();
    if (!voices.has_value())
        return;
    for (const auto* param : module.getParameters())
        if (const auto* poly = dynamic_cast<const juce::AudioParameterBool*>(param);
            poly != nullptr && poly->paramID == "poly")
            poly_ = poly;
    if (poly_ != nullptr)
        blend_.addVoices(*voices, *poly_);
    if (voices->addsPitchInput)
        addedPitch_ = voices->pitch;
}

// A share stores the same parameters and, after them, the module's own Snap X, Y and Z.
ModuleSnapshots::ModuleSnapshots(ModuleSnapshots& own)
    : params_(own.params_)
    , slotOfParameter_(own.slotOfParameter_.size(), -1)
    , channels_(own.channels_)
    , perNote_(std::make_shared<const MorphPerNote>())
    , blend_(withSnapAxes(params_, own.controls_), {})
    , module_(own.module_)
    , shareOf_(&own) {
    params_ = withSnapAxes(std::move(params_), own.controls_);
    keptOut_.assign(params_.size(), 1);
    listen();
}

void ModuleSnapshots::listen() {
    for (size_t i = 0; i < params_.size(); ++i) {
        slotOfParameter_[(size_t)params_[i]->getParameterIndex()] = (int)i;
        params_[i]->addListener(this);
    }
}

ModuleSnapshots::~ModuleSnapshots() {
    leaveMacros();
    markActive(false);
    for (auto* param : params_)
        param->removeListener(this);
}

void ModuleSnapshots::addHosted(std::unique_ptr<HostedSnapshots> hosted) { hosted_ = std::move(hosted); }

int ModuleSnapshots::slotOf(const juce::AudioProcessorParameter& param) const noexcept {
    const int index = param.getParameterIndex();
    if (index < 0 || index >= (int)slotOfParameter_.size())
        return -1;
    const int slot = slotOfParameter_[(size_t)index];
    return slot >= 0 && params_[(size_t)slot] == &param ? slot : -1;
}

void ModuleSnapshots::markActive(bool active) {
    auto& all = drivenParameters();
    const juce::ScopedLock sl(all.lock);
    for (size_t p = 0; p < params_.size(); ++p) {
        // A share leaves what it does not drive to the module's own snapshots; those answer for what they keep out.
        if (active && (shareOf_ == nullptr || keptOut_[p] == 0))
            all.owners[params_[p]] = this;
        else if (const auto found = all.owners.find(params_[p]); found != all.owners.end() && found->second == this)
            all.owners.erase(found);
    }
    all.count.store((int)all.owners.size(), std::memory_order_relaxed);
}

// A list read back from storage has no ids: a snapshot with the name of one it replaces is that one again, so an undo
// keeps the selection. In a list of the same length one whose name is new is the one it stands in for, renamed.
void ModuleSnapshots::sanitise(std::vector<ModuleSnapshot>& list) {
    if ((int)list.size() > morph::kMaxShapes)
        list.resize((size_t)morph::kMaxShapes);
    for (auto& s : list) {
        s.name = s.name.trim().substring(0, morph::kMaxNameLength);
        for (auto& c : s.position)
            c = std::isfinite(c) ? juce::jlimit(0.0f, 1.0f, c) : 0.5f;
        s.values.resize(params_.size(), -1.0f);
        for (size_t p = 0; p < params_.size(); ++p)
            s.values[p] = std::isfinite(s.values[p]) && s.values[p] >= 0.0f ? juce::jmin(1.0f, s.values[p])
                                                                            : params_[p]->getDefaultValue();
        if (macro_ == nullptr)
            s.members.clear();
    }
    morph::assignColourSlots(list);
    std::set<int> taken;
    for (auto& s : list)
        if (s.id != 0 && !taken.insert(s.id).second)
            s.id = 0;
    for (auto& s : list)
        if (s.id == 0)
            for (const auto& old : list_)
                if (old.name == s.name && taken.insert(old.id).second) {
                    s.id = old.id;
                    break;
                }
    if (list.size() == list_.size())
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].id == 0 && taken.insert(list_[i].id).second)
                list[i].id = list_[i].id;
    for (auto& s : list)
        if (s.id == 0)
            s.id = nextId_++;
}

void ModuleSnapshots::setList(std::vector<ModuleSnapshot> list) {
    if (macro_ != nullptr)
        macro_->collectEdits();
    sanitise(list);
    if (macro_ != nullptr && restoring_ == 0)
        macro_->prepareList(list);
    if (hosted_ != nullptr)
        hosted_->prepareList(list);
    if (list == list_)
        return;
    if (hosted_ != nullptr)
        hosted_->rememberResting();
    const bool wasBlending = isBlending();
    const auto resting = wasBlending ? restingValues() : std::vector<float>();
    const int selectedId = selected_ >= 0 ? list_[(size_t)selected_].id : 0;
    auto notes = *perNote_;
    followSnapshots(notes.keys, list_, list);
    if (!(notes == *perNote_))
        perNote_ = std::make_shared<const MorphPerNote>(notes);
    list_ = std::move(list);
    selected_ = -1;
    for (int i = 0; i < (int)list_.size(); ++i)
        if (list_[(size_t)i].id == selectedId)
            selected_ = i;
    count_.store((int)list_.size(), std::memory_order_relaxed);
    if (wasBlending && !isBlending()) {
        putBackResting(resting);
        markActive(false);
    } else if (!wasBlending && isBlending()) {
        markActive(true);
    }
    if (macro_ != nullptr)
        macro_->relinkMembers();
    if (wasBlending && !isBlending() && hosted_ != nullptr)
        hosted_->publish(); // lets go of the plugin before a macro takes hold of it
    if (wasBlending != isBlending())
        relink(PutBack::Yes, wasBlending ? &resting : nullptr);
    if (list_.empty()) {
        keptOut_.assign(params_.size(), 0);
        if (hosted_ != nullptr)
            hosted_->forgetChoices();
        if (macro_ != nullptr)
            macro_->keptOut_.clear();
        perNote_ = std::make_shared<const MorphPerNote>();
        // Through the base class: juce::AudioParameterFloat hides getDefaultValue().
        for (juce::RangedAudioParameter* control : std::initializer_list<juce::RangedAudioParameter*>{
                 controls_.x, controls_.y, controls_.z, controls_.threeD})
            control->setValueNotifyingHost(control->getDefaultValue());
    }
    if (restoring_ > 0)
        blend_.dropHolds();
    if (restoring_ > 0 && hosted_ != nullptr)
        hosted_->dropHolds();
    publish();
}

// The knobs take over where the blend left them; `resting` was read while the snapshots still drove them.
void ModuleSnapshots::putBackResting(const std::vector<float>& resting) {
    const ScopedRestore restore(this);
    for (size_t p = 0; p < params_.size(); ++p)
        if (keptOut_[p] == 0)
            params_[p]->setValueNotifyingHost(resting[p]);
}

ModuleSnapshot ModuleSnapshots::capture(const juce::String& name) const {
    ModuleSnapshot s;
    s.name = name;
    s.position = restingRing();
    for (const auto* param : params_)
        s.values.push_back(shownValueOf(*param));
    if (hosted_ != nullptr)
        s.plugin = hosted_->capture();
    if (macro_ != nullptr)
        macro_->capture(s);
    return s;
}

void ModuleSnapshots::setSelected(int index) noexcept {
    selected_ = index >= 0 && index < (int)list_.size() ? index : -1;
}

int ModuleSnapshots::editTarget() const noexcept {
    if (!isBlending())
        return -1;
    if (leader_ != nullptr)
        return leader_->editTarget();
    return selected_ >= 0 ? selected_ : nearestSnapshot(table_, restingRing(), is3D());
}

juce::StringArray ModuleSnapshots::keptOut() const {
    juce::StringArray ids;
    for (size_t p = 0; p < params_.size(); ++p)
        if (keptOut_[p] != 0)
            ids.add(params_[p]->paramID);
    if (hosted_ != nullptr)
        ids.addArray(hosted_->keptOut());
    if (macro_ != nullptr)
        ids.addArray(macro_->keptOut_);
    return ids;
}

// A parameter that leaves the blend keeps the value it rested at.
void ModuleSnapshots::setKeptOut(const juce::StringArray& paramIds) {
    if (macro_ != nullptr) {
        setMembersKeptOut(paramIds);
        return;
    }
    if (hosted_ != nullptr)
        hosted_->setKeptOut(paramIds);
    std::vector<char> next(params_.size(), 0);
    if (!list_.empty())
        for (size_t p = 0; p < params_.size(); ++p)
            next[p] = paramIds.contains(params_[p]->paramID) ? 1 : 0;
    if (next == keptOut_)
        return;
    const auto resting = restingValues();
    const auto before = std::exchange(keptOut_, next);
    publish();
    const ScopedRestore restore(this);
    for (size_t p = 0; p < params_.size(); ++p)
        if (keptOut_[p] != 0 && before[p] == 0)
            params_[p]->setValueNotifyingHost(resting[p]);
}

void ModuleSnapshots::setPerNote(const MorphPerNote& perNote) {
    if (list_.empty())
        return;
    auto next = perNote;
    next.smoothness =
        std::isfinite(next.smoothness) ? juce::jlimit(0.0f, 1.0f, next.smoothness) : MorphPerNote::kDefaultSmoothness;
    for (auto& key : next.keys)
        if (key < 0 || key >= (int)list_.size())
            key = MorphPerNote::kUnassigned;
    if (next == *perNote_)
        return;
    perNote_ = std::make_shared<const MorphPerNote>(next);
    publish();
}

bool ModuleSnapshots::canPlayPerNote() const noexcept { return poly_ != nullptr && poly_->get(); }

MorphNoteDots::Dots ModuleSnapshots::noteDots() const noexcept {
    const auto* voices = blend_.voices();
    return voices != nullptr ? voices->dots().read() : MorphNoteDots::Dots{};
}

const SnapshotVoices* ModuleSnapshots::playingVoices() const noexcept {
    const auto* voices = blend_.voices();
    return voices != nullptr && voices->isPlaying() ? voices : nullptr;
}

std::array<float, kSnapAxes> ModuleSnapshots::restingRing() const {
    if (shareOf_ != nullptr)
        return leader_ != nullptr ? leader_->restingRing() : std::array<float, kSnapAxes>{0.5f, 0.5f, 0.5f};
    return {restingValueOf(*controls_.x), restingValueOf(*controls_.y), restingValueOf(*controls_.z)};
}

std::array<float, kSnapAxes> ModuleSnapshots::currentRing() const {
    if (leader_ != nullptr)
        return leader_->currentRing();
    return isBlending() && blend_.isActive() ? blend_.currentRing() : restingRing();
}

bool ModuleSnapshots::is3D() const {
    if (shareOf_ != nullptr)
        return leader_ != nullptr && leader_->is3D();
    return controls_.threeD->get();
}

std::vector<float> ModuleSnapshots::restingValues() const {
    std::vector<float> out(params_.size(), 0.0f);
    if (isBlending())
        blendSnapshots(table_, restingRing(), is3D(), out.data());
    else
        for (size_t p = 0; p < params_.size(); ++p)
            out[p] = params_[p]->getValue();
    return out;
}

std::optional<float> ModuleSnapshots::restingValue(const juce::AudioProcessorParameter& param) const {
    const int p = slotOf(param);
    if (p < 0 && hosted_ != nullptr)
        return hosted_->restingValue(param);
    if (p < 0 || !isBlending() || keptOut_[(size_t)p] != 0)
        return {};
    return restingValues()[(size_t)p];
}

bool ModuleSnapshots::isHandOn(const juce::AudioProcessorParameter& param) const {
    const int p = slotOf(param);
    if (p < 0 && hosted_ != nullptr)
        return hosted_->isHandOn(param);
    return p >= 0 && blend_.isHandDown(p);
}

float ModuleSnapshots::heldValue(const juce::AudioProcessorParameter& param) const {
    const int p = slotOf(param);
    if (p < 0 && hosted_ != nullptr)
        return hosted_->heldValue(param);
    return p >= 0 ? blend_.notedValue(p) : param.getValue();
}

std::atomic<bool>* ModuleSnapshots::laneStampFor(const juce::AudioProcessorParameter& param) noexcept {
    const int p = slotOf(param);
    if (p < 0 && hosted_ != nullptr)
        return hosted_->laneStampFor(param);
    return p >= 0 ? blend_.laneStamp(p) : nullptr;
}

// A list that does not blend goes over as an empty table, and only to take back one that did.
void ModuleSnapshots::publish() {
    ++generation_;
    if (hosted_ != nullptr) {
        hosted_->publish();
        if (leader_ != nullptr && hosted_->moves_)
            leader_->macro_->keepPlugin(shareOf_->uuid_, list_, hosted_->leftOut());
    }
    if (!isBlending() && table_.count() == 0)
        return;
    SnapshotTable table;
    table.generation = generation_;
    table.keptOut = keptOut_;
    for (auto* param : params_)
        table.stepped.push_back(dynamic_cast<juce::AudioParameterFloat*>(param) == nullptr ? 1 : 0);
    for (const auto& s : list_) {
        if (!isBlending())
            break;
        table.xs.push_back(s.position[0]);
        table.ys.push_back(s.position[1]);
        table.zs.push_back(s.position[2]);
        table.ids.push_back(s.id);
        table.values.insert(table.values.end(), s.values.begin(), s.values.end());
    }
    table.perNote = perNote_;
    table.ring = macroRing();
    table.orderByX.resize(table.xs.size());
    std::iota(table.orderByX.begin(), table.orderByX.end(), 0);
    std::stable_sort(table.orderByX.begin(), table.orderByX.end(),
                     [&](int a, int b) { return table.xs[(size_t)a] < table.xs[(size_t)b]; });
    table_ = table;
    blend_.publish(std::make_unique<SnapshotTable>(std::move(table)));
}

// `newValue` is what the writer asked for; the live parameter may already read what the audio thread blended over it.
void ModuleSnapshots::parameterValueChanged(int parameterIndex, float newValue) {
    const int p = parameterIndex >= 0 && parameterIndex < (int)slotOfParameter_.size()
                      ? slotOfParameter_[(size_t)parameterIndex]
                      : -1;
    if (p < 0)
        return;
    blend_.noteValue(p, newValue);
    if (restoring_ > 0 || !isBlending() || keptOut_[(size_t)p] != 0)
        return;
    const int target = editTarget();
    auto& value = list_[(size_t)target].values[(size_t)p];
    const float edited = juce::jlimit(0.0f, 1.0f, newValue);
    if (value == edited)
        return;
    value = edited;
    publish();
    if (leader_ != nullptr)
        leader_->macro_->noteEdit(target, shareOf_->uuid_, params_[(size_t)p]->paramID, edited);
}

void ModuleSnapshots::parameterGestureChanged(int parameterIndex, bool gestureIsStarting) {
    if (parameterIndex < 0 || parameterIndex >= (int)slotOfParameter_.size())
        return;
    const int p = slotOfParameter_[(size_t)parameterIndex];
    if (p < 0)
        return;
    if (gestureIsStarting)
        blend_.noteValue(p, restingValueOf(*params_[(size_t)p]));
    blend_.setHandDown(p, gestureIsStarting);
}

void ModuleSnapshots::prepare(double sampleRate) {
    if (share_ != nullptr) // first: the module's own ring may be among what the macro drives
        share_->prepare(sampleRate);
    blend_.prepare(sampleRate);
    if (hosted_ != nullptr)
        hosted_->prepare(sampleRate);
    if (!isBlending())
        return;
    const auto resting = restingValues();
    for (size_t p = 0; p < params_.size(); ++p)
        if (keptOut_[p] == 0)
            params_[p]->setValue(resting[p]);
}

juce::var ModuleSnapshots::toVar() const {
    if (list_.empty())
        return {};
    if (hosted_ != nullptr)
        hosted_->collectEdits();
    if (macro_ != nullptr)
        macro_->collectEdits();
    juce::Array<juce::var> items;
    for (const auto& s : list_) {
        auto* item = new juce::DynamicObject();
        item->setProperty("name", s.name);
        item->setProperty("colourIndex", s.colourIndex);
        if (s.colour.has_value())
            item->setProperty("colour", (juce::int64)*s.colour);
        juce::Array<juce::var> position;
        for (const float c : s.position)
            position.add((double)c);
        item->setProperty("position", position);
        auto* values = new juce::DynamicObject();
        for (size_t p = 0; p < params_.size(); ++p)
            values->setProperty(params_[p]->paramID, (double)s.values[p]);
        item->setProperty("values", juce::var(values));
        if (hosted_ != nullptr)
            item->setProperty(HostedSnapshots::kValuesKey, hosted_->valuesToVar(s));
        if (macro_ != nullptr)
            macro_->toVar(*item, s);
        items.add(juce::var(item));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty("version", 1);
    juce::Array<juce::var> kept;
    for (const auto& id : keptOut())
        kept.add(id);
    root->setProperty("keptOut", kept);
    root->setProperty("items", items);
    if (hosted_ != nullptr) {
        hosted_->leftOutToVar(*root);
        hosted_->wholeKeyToVar(*root);
    }
    if (macro_ != nullptr)
        macro_->toVar(*root);
    if (!perNote_->isDefault())
        root->setProperty("perNote", perNote_->toVar());
    return juce::var(root);
}

void ModuleSnapshots::fromVar(const juce::var& v) {
    std::vector<ModuleSnapshot> list;
    if (const auto* items = v.getProperty("items", {}).getArray())
        for (const auto& item : *items) {
            if (!item.isObject() || (int)list.size() >= morph::kMaxShapes)
                continue;
            ModuleSnapshot s;
            s.name = item.getProperty("name", {}).toString();
            if (const auto slot = item.getProperty("colourIndex", {}); morph::isFiniteNumber(slot))
                if (const double n = (double)slot; n >= 0.0 && n < (double)morph::kMaxShapes)
                    s.colourIndex = (int)n;
            if (const auto colour = item.getProperty("colour", {}); morph::isFiniteNumber(colour))
                if (const double argb = (double)colour; argb >= 0.0 && argb <= 4294967295.0)
                    s.colour = (juce::uint32)(juce::int64)argb;
            if (const auto* position = item.getProperty("position", {}).getArray())
                for (int a = 0; a < juce::jmin(kSnapAxes, position->size()); ++a)
                    s.position[(size_t)a] = unitOr((*position)[a], 0.5f);
            const auto values = item.getProperty("values", {});
            for (const auto* param : params_)
                s.values.push_back(unitOr(values.getProperty(param->paramID, {}), param->getDefaultValue()));
            if (hosted_ != nullptr)
                s.plugin = HostedSnapshots::valuesFromVar(item.getProperty(HostedSnapshots::kValuesKey, {}));
            if (macro_ != nullptr)
                MacroSnapshots::fromVar(s, item);
            list.push_back(std::move(s));
        }
    juce::StringArray kept;
    if (const auto* ids = v.getProperty("keptOut", {}).getArray())
        for (const auto& id : *ids)
            kept.add(id.toString());
    const ScopedRestore restore(this);
    if (macro_ != nullptr)
        macro_->membersFromVar(v);
    if (hosted_ != nullptr)
        hosted_->beginRestore(v);
    setList(std::move(list));
    setKeptOut(kept);
    setPerNote(MorphPerNote::fromVar(v.getProperty("perNote", {})));
}

const ModuleSnapshots* snapshotsOf(const juce::AudioProcessor* processor) noexcept {
    const auto* module = dynamic_cast<const ModuleBase*>(processor);
    return module != nullptr ? module->getSnapshots() : nullptr;
}

ModuleSnapshots* snapshotsOf(juce::AudioProcessor* processor) noexcept {
    auto* module = dynamic_cast<ModuleBase*>(processor);
    return module != nullptr ? module->getSnapshots() : nullptr;
}

std::optional<float> drivenRestingValueOf(const juce::AudioProcessorParameter& param) {
    const auto* driver = driverOf(param);
    return driver != nullptr ? driver->restingValue(param) : std::nullopt;
}

float restingValueOf(const juce::AudioProcessorParameter& param) {
    return drivenRestingValueOf(param).value_or(param.getValue());
}

bool snapshotsDrive(const juce::AudioProcessorParameter& param) {
    const auto* driver = driverOf(param);
    return driver != nullptr && driver->restingValue(param).has_value();
}

bool isHandOn(const juce::AudioProcessorParameter& param) {
    return snapshotsDrive(param) && driverOf(param)->isHandOn(param);
}

float shownValueOf(const juce::AudioProcessorParameter& param) {
    return isHandOn(param) ? driverOf(param)->heldValue(param) : restingValueOf(param);
}

const ModuleSnapshots* snapshotsDriving(const juce::AudioProcessorParameter& param) {
    return snapshotsDrive(param) ? driverOf(param) : nullptr;
}

} // namespace synth
