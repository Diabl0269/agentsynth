// MidiRemotePanelModes.cpp (docs/control/midi-remote-launch-control-xl3.md#in-the-controllers-panel): the panel's view
// of a controller that runs by itself. It draws the very table the device's lights and screen are drawn from, so the
// two cannot disagree, and it follows that table on the panel's gated activity tick: a new layout refreshes the cells
// in place, a value alone goes straight to its cell.

#include "MidiRemotePanelComponent.h"
#include "Modules/Snapshots/RestingValue.h"

#include "MidiRemote/Surface/SurfaceController.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

#include <algorithm>

namespace synth::ui {

using Job = synth::midi::LaunchControlJob;
using State = ControllerCellLook::State;
namespace lcxl = synth::midi::lcxl;

namespace {

bool isStripButton(int index) { return index >= lcxl::kTopButton && index < lcxl::kPlay; }

// The device's lights are fixed colours; the panel wears the theme's own for the same things.
juce::Colour valueColourOf(const Job& job, const decltype(synth::theme::Theme::colors)& colors) {
    switch (job.kind) {
    case Job::Kind::solo:
        return colors.hueAmber;
    case Job::Kind::mute:
    case Job::Kind::arm:
    case Job::Kind::record:
        return colors.error;
    case Job::Kind::play:
        return colors.success;
    case Job::Kind::page:
    case Job::Kind::track:
    case Job::Kind::topRow:
    case Job::Kind::bottomRow:
    case Job::Kind::playhead:
    case Job::Kind::zoom:
    case Job::Kind::trackHeight:
    case Job::Kind::loopStart:
    case Job::Kind::loopEnd:
    case Job::Kind::loopOnOff:
    case Job::Kind::marker:
    case Job::Kind::tempo:
        return colors.accent;
    default:
        return job.litColour;
    }
}

// A control with nothing to do rests at zero, unlit.
float shownValueOf(const Job& job, int index) {
    if (!job.available)
        return 0.0f;
    return index < lcxl::kTopButton ? job.value : (job.lit ? 1.0f : 0.0f);
}

// The user's own assignment of a parameter shows the parameter, like an automatic job; one of a command has nothing to
// stand at, so it shows the hardware.
bool followsTarget(const Job& job) { return !job.own || (job.available && job.valueText.isNotEmpty()); }

juce::String shownTextOf(const Job& job, int index) {
    if (index < lcxl::kTopButton)
        return job.valueText;
    return isStripButton(index) ? juce::String(job.lit ? "On" : "Off") : juce::String();
}

// A module's settings and the transport knobs are all of one owner (the rows say which), so their cells name the job.
bool namedBySetting(const Job& job) { return job.kind >= Job::Kind::setting; }

juce::String spokenOf(const Job& job) {
    if (job.label.isEmpty())
        return job.setting.isNotEmpty() ? job.setting : job.valueText;
    return job.setting.isEmpty() ? job.label : job.label + ", " + job.setting;
}

int modeIndexOf(synth::midi::LaunchControlMode mode) {
    switch (mode) {
    case synth::midi::LaunchControlMode::mixer:
        return 0;
    case synth::midi::LaunchControlMode::control:
        return 1;
    case synth::midi::LaunchControlMode::custom:
        break;
    }
    return -1;
}

} // namespace

void MidiRemotePanelComponent::setSurfaceController(synth::midi::SurfaceController* surfaces) {
    if (surfaces == surfaces_)
        return;
    surfaces_ = surfaces;
    if (surfaces_ != nullptr && learnController_ != nullptr)
        rebuildFromProfiles();
}

// The cells hold colours taken from the theme, so a new theme lays them out again.
void MidiRemotePanelComponent::lookAndFeelChanged() {
    if (surfaces_ != nullptr && learnController_ != nullptr)
        refreshSurfaceForSelectedProfile();
}

void MidiRemotePanelComponent::showModes(const synth::ControllerProfile& profile) {
    const auto* jobs = surfaces_ != nullptr ? surfaces_->jobsFor(profile.id) : nullptr;
    pageStrip_.setModesShown(jobs != nullptr, profile.id == shownModesProfileId_);
    shownModesProfileId_ = profile.id;
    shownJobsLayout_ = jobs != nullptr ? jobs->layoutRevision : -1;
    shownJobsRevision_ = jobs != nullptr ? jobs->revision : -1;
    if (jobs != nullptr)
        pageStrip_.setMode(modeIndexOf(jobs->mode));
}

// The user's own assignment keeps the words the panel already found for it and turns violet. In the device's Custom
// modes nothing runs by itself, so a control that follows the selection keeps its ordinary look there.
void MidiRemotePanelComponent::applyJob(const synth::Control& control,
                                        ControllerSurfaceComponent::CellModel& cell) const {
    const auto* jobs = surfaces_ != nullptr ? surfaces_->jobsFor(selectedProfileId_) : nullptr;
    const int index = jobs != nullptr ? lcxl::indexOf(control.message) : -1;
    if (index < 0)
        return;
    const auto& job = jobs->controls[(size_t)index];
    const auto& colors = synth::theme::themeOf(*this).colors;
    ControllerCellLook look;
    if (job.own) {
        look.state = State::own;
        look.labelColour = look.valueColour = colors.midiMapped;
        if (job.setting.isNotEmpty() && !cell.isWarning)
            cell.assignmentLabel = job.setting;
        cell.isMapped = true;
        look.followsTarget = followsTarget(job);
        if (look.followsTarget) {
            cell.initialValue = shownValueOf(job, index);
            cell.valueText = shownTextOf(job, index);
        }
        cell.look = look;
        return;
    }
    if (jobs->mode == synth::midi::LaunchControlMode::custom && cell.isMapped)
        return;

    cell.isMapped = false;
    cell.isWarning = false;
    look.state = job.available ? State::automatic : State::idle;
    look.valueColour = valueColourOf(job, colors);
    // The transport knobs have no owner whose colour they would wear.
    const bool transport = job.kind > Job::Kind::setting;
    look.labelColour = index >= lcxl::kTopButton ? colors.textMuted : transport ? look.valueColour : job.colour;
    look.centred = job.kind == Job::Kind::pan;
    look.spoken = spokenOf(job);
    const auto& name = namedBySetting(job) ? job.setting : job.label;
    cell.assignmentLabel = name.isNotEmpty() ? name : juce::String("-");
    cell.initialValue = shownValueOf(job, index);
    cell.valueText = shownTextOf(job, index);
    cell.look = look;
}

void MidiRemotePanelComponent::nameJobRows(const synth::ControllerProfile& profile) {
    const auto* jobs = surfaces_ != nullptr ? surfaces_->jobsFor(profile.id) : nullptr;
    std::vector<ControllerSurfaceComponent::RowName> rows;
    if (jobs != nullptr)
        for (const auto& row : jobs->rows)
            rows.push_back({row.name, row.place, {}, {}});
    for (const auto& control : profile.controls) {
        const int index = jobs != nullptr ? lcxl::indexOf(control.message) : -1;
        if (index >= 0 && index < lcxl::kPlay)
            rows[(size_t)(index / lcxl::kStrips)].controlIds.push_back(control.id);
    }
    controllerSurface_.setRowNames(std::move(rows));
}

void MidiRemotePanelComponent::refreshJobs() {
    const auto* profile = findSelectedProfile();
    const auto* jobs = surfaces_ != nullptr && profile != nullptr ? surfaces_->jobsFor(profile->id) : nullptr;
    if ((jobs != nullptr ? jobs->layoutRevision : -1) != shownJobsLayout_) {
        refreshSurfaceForSelectedProfile();
        if (profile == nullptr)
            return;
        const auto selected = std::find_if(profile->controls.begin(), profile->controls.end(),
                                           [&](const auto& c) { return c.id == selectedControlId_; });
        // Only when its own words changed: a rebuild would take a name being typed there away.
        if (selected != profile->controls.end() && inspectorJobNote(*selected) != shownJobNote_)
            refreshInspectorForSelection();
        return;
    }
    if (jobs == nullptr || jobs->revision == shownJobsRevision_)
        return;
    shownJobsRevision_ = jobs->revision;
    for (const auto& control : profile->controls) {
        const int index = lcxl::indexOf(control.message);
        if (index < 0)
            continue;
        const auto& job = jobs->controls[(size_t)index];
        if (job.available && followsTarget(job))
            controllerSurface_.setJobValue(control.id, shownValueOf(job, index), shownTextOf(job, index));
    }
}

juce::String MidiRemotePanelComponent::inspectorJobNote(const synth::Control& control) const {
    const auto* jobs = surfaces_ != nullptr ? surfaces_->jobsFor(selectedProfileId_) : nullptr;
    const int index = jobs != nullptr ? lcxl::indexOf(control.message) : -1;
    if (index < 0)
        return {};
    const auto& job = jobs->controls[(size_t)index];
    if (job.own)
        return "Your assignment. Used in Mixer and Control. Clear it to get the automatic job back.";
    if (jobs->mode == synth::midi::LaunchControlMode::custom)
        return "Nothing runs by itself in the device's Custom modes. Only your own assignments act.";
    if (!job.available)
        return "Nothing to do right now.";
    return "Automatic: " + spokenOf(job) + ". Assign it yourself and it keeps your job.";
}

} // namespace synth::ui
