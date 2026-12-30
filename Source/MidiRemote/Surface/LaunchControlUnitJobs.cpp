// LaunchControlUnit's job table: the layout (which channel, send, button), rebuilt only when something moved, and the
// live half (values, lit buttons), read once per drain tick.
#include "LaunchControlUnit.h"

#include "MidiRemote/ContinuousTarget.h"
#include "MidiRemote/Surface/StripActions.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "UI/Mixer/MixerFaderTaper.h"

#include <algorithm>

namespace synth::midi {

using Kind = LaunchControlJob::Kind;

namespace {

constexpr int kSendRows = 2;
constexpr int kPanRow = 2;
constexpr int kValueTextLength = 1024; // as getCurrentValueAsText asks

// The device's lights are the same whatever theme the app wears: the default theme's solo, arm and mapped tones.
const juce::Colour kSoloLight{0xffFFD23D};
const juce::Colour kArmLight{0xffE5484D};
const juce::Colour kMuteLight{0xffE5484D};
const juce::Colour kPlayLight{0xff46C66B};
const juce::Colour kMoveLight{0xffDDE3F0};
const juce::Colour kOwnLight{0xffB48EF5};

bool runsSameCommand(int index, const RemoteMappingSnapshot::Slot& slot) {
    if (!slot.target.isAction())
        return false;
    return (index == lcxl::kPlay && slot.target.action.actionId == "transportTogglePlayStop") ||
           (index == lcxl::kRecord && slot.target.action.actionId == "transportRecord");
}

bool sameMeaning(const LaunchControlJob& a, const LaunchControlJob& b) {
    return a.kind == b.kind && a.own == b.own && a.available == b.available && a.label == b.label &&
           a.setting == b.setting && a.colour == b.colour && a.litColour == b.litColour;
}

} // namespace

const MixerColumn* LaunchControlUnit::stripAt(int strip) const noexcept {
    const auto index = static_cast<std::size_t>(bankOffset_ + strip);
    return index < context_.strips.size() ? &context_.strips[index] : nullptr;
}

int LaunchControlUnit::mostSends() const noexcept {
    std::size_t most = 0;
    for (const auto& strip : context_.strips)
        most = std::max(most, strip.sends.size());
    return static_cast<int>(most);
}

void LaunchControlUnit::refreshJobs() {
    pollControlState();
    const auto* snapshot = context_.engine.publisher().live();
    const auto generation = snapshot != nullptr ? snapshot->generation : 0;
    const auto before = jobs_;
    if (layoutStale_ || generation != snapshotGeneration_) {
        snapshotGeneration_ = generation;
        layoutStale_ = false;
        rebuildLayout();
        applyOwnAssignments(snapshot);
        bool changed = before.mode != jobs_.mode || before.rows != jobs_.rows || before.title != jobs_.title;
        bool newlyOwn = false;
        for (int i = 0; i < lcxl::kControlCount; ++i) {
            const auto& old = before.controls[static_cast<std::size_t>(i)];
            changed = changed || !sameMeaning(old, job(i));
            if (old.own == job(i).own)
                continue;
            // The other half of the app has been driving this control: what it shows and where it stands is not ours.
            newlyOwn = newlyOwn || job(i).own;
            if (renderer_ != nullptr)
                renderer_->forget(i);
            if (i >= lcxl::kFader && i < lcxl::kTopButton)
                faders_[static_cast<std::size_t>(i - lcxl::kFader)] = {};
        }
        if (newlyOwn)
            context_.engine.resendFeedback();
        if (changed)
            ++jobs_.layoutRevision;
    }
    for (int i = 0; i < lcxl::kControlCount; ++i)
        refreshLiveState(i, snapshot);
    if (before.layoutRevision != jobs_.layoutRevision || before.controls != jobs_.controls)
        ++jobs_.revision;
}

void LaunchControlUnit::rebuildLayout() {
    page_ = juce::jlimit(0, juce::jmax(0, (mostSends() - 1) / kSendRows), page_);
    const auto previous = jobs_.controls;
    jobs_.controls = {};
    jobs_.rows = {};
    jobs_.title = {};
    bindings_ = {};
    if (jobs_.mode == LaunchControlMode::custom)
        return;
    for (int strip = 0; strip < lcxl::kStrips; ++strip)
        layOutStrip(strip);
    if (jobs_.mode == LaunchControlMode::control) {
        layOutModuleSettings();
        layOutTransport();
    }
    layOutSideButtons();
    layOutRows();
    // The live half carries over, so a rebuild that changes nothing reads as no change.
    for (std::size_t i = 0; i < previous.size(); ++i) {
        jobs_.controls[i].value = previous[i].value;
        // A module knob's text is read afresh: two modules can show alike and read differently.
        if (sameMeaning(previous[i], jobs_.controls[i]) && previous[i].kind < Kind::setting)
            jobs_.controls[i].valueText = previous[i].valueText;
    }
}

void LaunchControlUnit::layOutStrip(int strip) {
    const auto* column = stripAt(strip);
    if (column == nullptr)
        return;
    const auto assign = [&](int index, Kind kind, const juce::String& setting, const juce::String& paramId,
                            juce::Colour lit = {}) {
        auto& target = job(index);
        target.kind = kind;
        target.available = true;
        target.label = column->name;
        target.setting = setting;
        target.colour = column->colour;
        target.litColour = lit.isTransparent() ? column->colour : lit;
        binding(index).node = column->nodeId;
        binding(index).paramId = paramId;
    };
    // Control mode's knob rows are laid out apart (LaunchControlUnitControl.cpp).
    if (jobs_.mode == LaunchControlMode::mixer) {
        for (int row = 0; row < kSendRows; ++row) {
            const auto nth = static_cast<std::size_t>(page_ * kSendRows + row);
            if (nth >= column->sends.size())
                continue;
            const auto& send = column->sends[nth];
            const auto goesTo =
                std::find_if(context_.strips.begin(), context_.strips.end(),
                             [&](const MixerColumn& other) { return other.nodeId == send.targetNodeId; });
            assign(row * lcxl::kStrips + strip, Kind::send, send.targetName,
                   ChannelStripModule::getSendLevelParameterId(send.slot),
                   goesTo != context_.strips.end() ? goesTo->colour : juce::Colour());
        }
        assign(kPanRow * lcxl::kStrips + strip, Kind::pan, "Pan", "pan");
    }
    assign(lcxl::kFader + strip, Kind::volume, "Volume", "gain");

    const int top = lcxl::kTopButton + strip;
    if (!topRowArms_) {
        assign(top, Kind::solo, "Solo", {}, kSoloLight);
    } else if (column->feedingTracks.size() == 1) {
        assign(top, Kind::arm, "Record arm", {}, kArmLight);
        binding(top).track = column->feedingTracks.front();
    }
    if (bottomRowSelects_)
        assign(lcxl::kBottomButton + strip, Kind::select, "Select", {}, column->colour);
    else
        assign(lcxl::kBottomButton + strip, Kind::mute, "Mute", "muted", kMuteLight);
}

void LaunchControlUnit::layOutSideButtons() {
    const auto assign = [&](int index, Kind kind, const juce::String& label, bool available, juce::Colour colour) {
        auto& target = job(index);
        target.kind = kind;
        target.label = label;
        target.available = available;
        target.colour = target.litColour = colour;
    };
    const int lastPage = (mostSends() - 1) / kSendRows;
    const int lastOffset = static_cast<int>(context_.strips.size()) - lcxl::kStrips;
    const bool pages = jobs_.mode == LaunchControlMode::mixer;
    assign(lcxl::kPlay, Kind::play, "Play", true, kPlayLight);
    assign(lcxl::kRecord, Kind::record, "Record", true, kArmLight);
    if (pages) {
        assign(lcxl::kPageUp, Kind::page, "Sends up", page_ > 0, kMoveLight);
        assign(lcxl::kPageDown, Kind::page, "Sends down", page_ < lastPage, kMoveLight);
    } else if (shift_) {
        const bool previous = neighbourModule(-1) != NodeID();
        const bool next = neighbourModule(1) != NodeID();
        assign(lcxl::kPageUp, Kind::page, "Previous module", previous, kMoveLight);
        assign(lcxl::kPageDown, Kind::page, "Next module", next, kMoveLight);
    } else {
        assign(lcxl::kPageUp, Kind::page, "Settings up", settingsPage_ > 0, kMoveLight);
        assign(lcxl::kPageDown, Kind::page, "Settings down", settingsPage_ < lastSettingsPage(), kMoveLight);
    }
    assign(lcxl::kTrackLeft, Kind::track, "Channel left", bankOffset_ > 0, kMoveLight);
    assign(lcxl::kTrackRight, Kind::track, "Channel right", bankOffset_ < lastOffset, kMoveLight);
    assign(lcxl::kSoloArm, Kind::topRow, topRowArms_ ? "Record arm" : "Solo", true,
           topRowArms_ ? kArmLight : kSoloLight);
    assign(lcxl::kMuteSelect, Kind::bottomRow, bottomRowSelects_ ? "Select" : "Mute", true,
           bottomRowSelects_ ? kMoveLight : kMuteLight);
}

void LaunchControlUnit::layOutRows() {
    const int total = static_cast<int>(context_.strips.size());
    if (jobs_.mode == LaunchControlMode::mixer) {
        for (int row = 0; row < kSendRows; ++row) {
            const int nth = page_ * kSendRows + row;
            juce::String target;
            bool mixed = false;
            for (int strip = 0; strip < lcxl::kStrips; ++strip) {
                const auto& send = job(row * lcxl::kStrips + strip);
                if (send.kind != Kind::send)
                    continue;
                mixed = mixed || (target.isNotEmpty() && target != send.setting);
                target = send.setting;
            }
            auto& text = jobs_.rows[static_cast<std::size_t>(row)];
            const juce::String number = "Send " + juce::String(nth + 1);
            text.name = target.isEmpty() || mixed ? number : target + " send";
            if (target.isEmpty())
                text.place = "Not used";
            else
                text.place = (mixed ? juce::String(nth + 1) : number) + " of " + juce::String(mostSends());
        }
        jobs_.rows[kPanRow].name = "Pan";
    } else if (module_) {
        const int total = static_cast<int>(module_->params.size());
        const int first = settingsPage_ * kSettingsPerPage + 1;
        const int last = std::min(total, (settingsPage_ + 1) * kSettingsPerPage);
        const auto shown =
            total <= kSettingsPerPage ? juce::String(total) : juce::String(first) + " to " + juce::String(last);
        jobs_.title = module_->title;
        jobs_.rows[0] = {module_->title, "Selected module, " + shown + " of " + juce::String(total) + " settings"};
        jobs_.rows[kPanRow].name = "Transport";
    } else {
        jobs_.title = "Select a module";
        jobs_.rows[0].name = jobs_.title;
        jobs_.rows[kPanRow].name = "Transport";
    }
    jobs_.rows[3].name = "Volume";
    if (total == 0)
        jobs_.rows[3].place = "No channels";
    else
        jobs_.rows[3].place = "Channels " + juce::String(bankOffset_ + 1) + " to " +
                              juce::String(std::min(total, bankOffset_ + lcxl::kStrips)) + " of " + juce::String(total);
    jobs_.rows[4] = {topRowArms_ ? "Record arm" : "Solo",
                     juce::String("Solo/Arm button: ") + (topRowArms_ ? "solo" : "record arm")};
    jobs_.rows[5] = {bottomRowSelects_ ? "Select" : "Mute",
                     juce::String("Mute/Select button: ") + (bottomRowSelects_ ? "mute" : "select")};
}

// Asked the way the MIDI path asks while the port is open. An unplugged controller has no source in the table, but its
// assignments still stand and the panel still shows them, so then the slots themselves answer.
int LaunchControlUnit::ownSlotFor(int index, const RemoteMappingSnapshot& snapshot) const {
    const auto spec = lcxl::specOf(index);
    if (const int source = snapshot.findSource(sourceKey_); source >= 0)
        return snapshot.findSlot(source, spec.type, spec.channel, spec.number);
    const auto slot = std::find_if(snapshot.slots.begin(), snapshot.slots.end(), [&](const auto& s) {
        return s.onActivePage && s.profileId == profileId_ && s.spec == spec;
    });
    return slot != snapshot.slots.end() ? static_cast<int>(slot - snapshot.slots.begin()) : -1;
}

// The user's own assignments, read from the very table the MIDI thread routes by, so the lights, the panel and the
// routing cannot disagree about whose control it is. The shipped Play and Record do what the automatic job does, so
// they read as automatic.
void LaunchControlUnit::applyOwnAssignments(const RemoteMappingSnapshot* snapshot) {
    if (snapshot == nullptr)
        return;
    for (int i = 0; i < lcxl::kControlCount; ++i) {
        const int slotIndex = ownSlotFor(i, *snapshot);
        if (slotIndex < 0)
            continue;
        const auto& slot = snapshot->slots[static_cast<std::size_t>(slotIndex)];
        if (slot.transient || (jobs_.mode != LaunchControlMode::custom && runsSameCommand(i, slot)))
            continue;
        auto& target = job(i);
        target = {};
        target.own = true;
        target.available = !slot.orphaned;
        target.label = "Yours";
        target.colour = target.litColour = kOwnLight;
        if (slot.target.isContinuous())
            target.setting = continuousTargetDisplayName(slot.target.continuous.kind);
        else if (slot.param != nullptr && !slot.orphaned)
            target.setting = slot.param->getName(lcxl::kScreenTextLength);
        binding(i) = {};
        binding(i).ownSlot = slotIndex;
    }
}

void LaunchControlUnit::refreshOwnState(LaunchControlJob& target, const RemoteMappingSnapshot::Slot& slot) {
    if (slot.orphaned || slot.param == nullptr)
        return;
    const float value = shownValueOf(*slot.param); // not the live one: a snapshot blend moves that
    if (value != target.value || target.valueText.isEmpty())
        target.valueText = slot.param->getText(value, kValueTextLength);
    target.value = value;
    target.lit = value >= 0.5f;
}

void LaunchControlUnit::refreshLiveState(int index, const RemoteMappingSnapshot* snapshot) {
    auto& target = job(index);
    const auto& bound = binding(index);
    if (target.own) {
        if (snapshot != nullptr && bound.ownSlot >= 0)
            refreshOwnState(target, snapshot->slots[static_cast<std::size_t>(bound.ownSlot)]);
        return;
    }
    const auto& hooks = context_.hooks;
    switch (target.kind) {
    case Kind::send:
    case Kind::pan:
    case Kind::volume:
        if (auto* param = stripParameter(context_.graph, bound.node, bound.paramId)) {
            const float value = target.kind == Kind::volume
                                    ? synth::ui::faderDbToFraction(param->convertFrom0to1(param->getValue()))
                                    : param->getValue();
            if (value != target.value || target.valueText.isEmpty())
                target.valueText = param->getCurrentValueAsText();
            target.value = value;
        }
        break;
    case Kind::mute:
        if (auto* muted = stripParameter(context_.graph, bound.node, bound.paramId))
            target.lit = muted->getValue() > 0.5f;
        break;
    case Kind::solo:
        if (const auto* strip = stripModule(context_.graph, bound.node))
            target.lit = strip->isSoloed();
        break;
    case Kind::arm:
        target.lit = hooks.isTrackArmed && hooks.isTrackArmed(bound.track);
        break;
    case Kind::select:
        target.lit = hooks.isNodeSelected && hooks.isNodeSelected(bound.node);
        break;
    case Kind::play:
        target.lit = hooks.isPlaying && hooks.isPlaying();
        break;
    case Kind::record:
        target.lit = hooks.isRecording && hooks.isRecording();
        break;
    case Kind::page:
    case Kind::track:
    case Kind::topRow:
    case Kind::bottomRow:
        target.lit = true;
        break;
    case Kind::setting:
        if (auto* param = parameterOf(bound.node, bound.paramId, bound.paramIndexHint)) {
            const float value = shownValueOf(*param);
            if (value != target.value || target.valueText.isEmpty())
                target.valueText = param->getText(value, kValueTextLength);
            target.value = value;
        }
        break;
    case Kind::playhead:
    case Kind::zoom:
    case Kind::trackHeight:
    case Kind::loopStart:
    case Kind::loopEnd:
    case Kind::loopOnOff:
    case Kind::marker:
    case Kind::tempo:
        if (target.available)
            refreshTransportKnob(target);
        break;
    case Kind::none:
        break;
    }
}

} // namespace synth::midi
