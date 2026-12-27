// MainComponentTransportCommandRows.cpp -- the transport rows of the MainComponent command table
// (MainComponentCommandTable.cpp appends them after the focus and help rows).
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "ShortcutManager/AppCommands.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "ToastHost.h"
#include "Transport/MarkerJump.h"
#include "Transport/PunchCommands.h"
#include "Transport/TransportService.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TransportReadout.h"

namespace {
// The current marker beats, for jumpToAdjacentMarker (MarkerJump.h) -- getMarkers() is
// already sorted by beat, but the search itself doesn't require that, so this stays a plain copy
// rather than trusting the ordering invariant twice.
std::vector<double> markerBeats(const synth::TimelineDoc& doc) {
    std::vector<double> beats;
    beats.reserve(doc.getMarkers().size());
    for (const auto& marker : doc.getMarkers())
        beats.push_back(marker.beat);
    return beats;
}

// An explicit jump (Return to Start, a loop locator, a marker) glides the drawn cursor to its target; the audio jumps
// at once. Armed only when the jump was made, so a no-op leaves nothing armed for a later scrub.
bool glidedJump(MainComponent& m, bool jumped) {
    if (jumped)
        m.getTimelinePanel().getPlayhead().armLocateGlide();
    return jumped;
}

// With the timeline closed the transport bar is off screen, so a toggle key says what it did and offers to show the
// timeline. Button::triggerClick() posts its click, so the new state exists one message later: the toast is queued
// behind the click and reads the state then, never inverting a copy here.
void sayAfterClick(MainComponent& m, const juce::String& what, std::function<bool()> isOn) {
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(&m), what, isOn] {
        if (safe != nullptr)
            safe->toastHiddenTimeline(what + (isOn() ? " on" : " off"));
    });
}

// What Set Punch Range to Selection reads, as Set Loop to Selection does: a live range, else the selected clips' span.
synth::PunchSelection punchSelectionOf(MainComponent& m) {
    auto& lanes = m.getTimelinePanel().getClipLaneArea();
    if (const auto range = lanes.getRangeSpan())
        return std::make_pair(range->startBeat, range->endBeat);
    return lanes.getSelectedClipSpan();
}

// Applies a punch edit: the transport takes the range (the ruler's flags glide to it, one undo step follows from the
// transport poll) and the line says what happened, on the status bar and, with the timeline closed, as a toast.
bool applyPunchEdit(MainComponent& m, const synth::PunchEdit& edit) {
    if (edit.changed)
        m.getAudioEngine().getTransport().setPunch(edit.after.punchStartBeat, edit.after.punchEndBeat,
                                                   edit.after.punchEnabled);
    m.getStatusBar().showMessage(edit.message);
    m.toastHiddenTimeline(edit.message);
    return true;
}

// The punch rows (docs/timeline/punch.md), a template over MainComponent's private row type so MainComponent.h
// stays at its size cap.
template <class Spec>
std::vector<Spec> buildPunchRows() {
    return {
        {AppCommands::transportTogglePunch,
         "Toggle Punch In/Out",
         "Record only inside the punch range; switching on with no range starts from the loop, the selection or the "
         "bar",
         "Transport",
         "transportTogglePunch",
         {},
         [](MainComponent& m) {
             auto& transport = m.getAudioEngine().getTransport();
             return applyPunchEdit(m, synth::togglePunch(transport.getDocumentState(), punchSelectionOf(m),
                                                         transport.getPositionSnapshot().ppq, transport.getTempoMap()));
         }},
        {AppCommands::transportPunchToLoop,
         "Set Punch Range to Loop",
         "Make the punch range the loop's range and switch punch on",
         "Transport",
         "transportPunchToLoop",
         {},
         [](MainComponent& m) {
             auto& transport = m.getAudioEngine().getTransport();
             return applyPunchEdit(m, synth::punchToLoop(transport.getDocumentState(), transport.getTempoMap()));
         }},
        {AppCommands::transportPunchToSelection,
         "Set Punch Range to Selection",
         "Make the punch range the selected range, or the selected clips' span, and switch punch on",
         "Transport",
         "transportPunchToSelection",
         {},
         [](MainComponent& m) {
             auto& transport = m.getAudioEngine().getTransport();
             return applyPunchEdit(m, synth::punchToSelection(transport.getDocumentState(), punchSelectionOf(m),
                                                              transport.getTempoMap()));
         }},
        {AppCommands::transportClearPunch,
         "Clear Punch Range",
         "Forget the punch range and switch punch off",
         "Transport",
         "transportClearPunch",
         {},
         [](MainComponent& m) {
             return applyPunchEdit(m, synth::clearPunch(m.getAudioEngine().getTransport().getDocumentState()));
         }},
    };
}

// Tap tempo and the time display cycle (docs/timeline/transport.md), a template over the private row type like the
// punch rows. Both work with the timeline closed, where they say what they did.
template <class Spec>
std::vector<Spec> buildTapAndTimeRows() {
    return {
        {AppCommands::transportTapTempo,
         "Tap Tempo",
         "Tap in time with the song: the tempo follows the taps",
         "Transport",
         "transportTapTempo",
         {},
         [](MainComponent& m) {
             const int key = m.getShortcutManager().getBinding("transportTapTempo").getKeyCode();
             if (const auto bpm = m.getTimelinePanel().getTransportBar().tapTempoFromKey(key))
                 m.toastHiddenTimeline("Tempo " + juce::String(*bpm, 1) + " BPM");
             return true;
         }},
        {AppCommands::transportCycleTimeDisplay,
         "Cycle Time Display",
         "Switch the position readout and the ruler between bars, minutes and seconds, and both",
         "Transport",
         "transportCycleTimeDisplay",
         {},
         [](MainComponent& m) {
             auto& bar = m.getTimelinePanel().getTransportBar();
             bar.cycleTimeDisplayMode();
             m.toastHiddenTimeline("Time display: " + synth::ui::timeDisplayModeName(bar.getTimeDisplayMode()));
             return true;
         }},
    };
}

} // namespace

// ---- Transport: promoted to command-dispatched actions (docs/control/midi-remote.md#action-targets's
// prerequisite) so a MIDI Remote action target can invokeDirectly() them. Every row below reuses
// the transport bar's OWN choke point -- triggerClick() on its buttons for play/stop TOGGLE, loop,
// metronome and record, exactly the idiom togglePlayback established in MainComponentCommandTable.cpp -- so a
// command invocation and a mouse click on the bar can never disagree, and record still reaches
// MainComponent::handleRecordToggle's armed-track gate rather than bypassing it. Play/Stop as
// SEPARATE, direction-committing actions (rather than toggles) go straight to TransportService,
// guarded on the current snapshot so invoking "Play" while already playing is a no-op.
// Appended LAST in commandTable() (never interleaved -- see the snapSet id comment in
// AppCommands.h for why that is always safe) so MainComponentCommandTableTests.cpp's
// kExpectedOrder only gains a suffix.
// A command that points a popover or editor at a control of the timeline: it has no place until the show slide
// lands, and a slide closed again before it landed leaves nothing to point at.
std::function<bool(MainComponent&)> MainComponent::openOnceTimelineShown(std::function<void(MainComponent&)> open) {
    return [open](MainComponent& m) {
        m.focusRegions_.focusRegionById("timeline");
        m.timelineSlide_.whenSettled(
            [safe = juce::Component::SafePointer<MainComponent>(&m), sliding = m.timelineSlide_.isMoving(), open] {
                if (safe != nullptr && (!sliding || safe->isBottomDockVisible))
                    open(*safe);
            });
        return true;
    };
}

std::vector<MainComponent::CommandSpec> MainComponent::buildTransportCommandRows() {
    const auto openOnceShown = openOnceTimelineShown;
    std::vector<MainComponent::CommandSpec> rows = {
        {AppCommands::transportPlay,
         "Play",
         "Start the timeline transport",
         "Transport",
         "transportPlay",
         {},
         [](MainComponent& m) {
             auto& transport = m.audioEngine.getTransport();
             if (!transport.isDisplayHeld() && !transport.getPositionSnapshot().playing) {
                 transport.play();
                 m.countUsage(synth::telemetry::Feature::TimelineUsed); // the user started the timeline transport
             }
             return true;
         }},
        {AppCommands::transportStop,
         "Stop",
         "Stop the timeline transport",
         "Transport",
         "transportStop",
         {},
         [](MainComponent& m) {
             if (m.timelinePanel.stopClipLoopIfRunning())
                 return true;
             auto& transport = m.audioEngine.getTransport();
             if (!transport.isDisplayHeld() && transport.getPositionSnapshot().playing)
                 transport.stop();
             return true;
         }},
        {AppCommands::transportToggleLoop,
         "Toggle Looping",
         "Toggle looping using the current loop locators",
         "Transport",
         "transportToggleLoop",
         {},
         [](MainComponent& m) {
             m.timelinePanel.getTransportBar().getLoopButton().triggerClick();
             // The button's own light follows the transport on the next poll; the transport document holds the answer
             // at once (and says off when the locators span no range).
             sayAfterClick(m, "Loop", [safe = juce::Component::SafePointer<MainComponent>(&m)] {
                 return safe != nullptr && safe->getAudioEngine().getTransport().getDocumentState().loopEnabled;
             });
             return true;
         }},
        {AppCommands::transportRecord,
         "Record",
         "Toggle recording (armed-track gated, same as the transport bar's Record button)",
         "Transport",
         "transportRecord",
         {},
         [](MainComponent& m) {
             auto& button = m.timelinePanel.getTransportBar().getRecordButton();
             button.triggerClick();
             sayAfterClick(m, "Record", [safe = juce::Component::SafePointer<juce::Button>(&button)] {
                 return safe != nullptr && safe->getToggleState();
             });
             return true;
         }},
        {AppCommands::transportToggleMetronome,
         "Toggle Metronome",
         "Toggle the metronome click",
         "Transport",
         "transportToggleMetronome",
         {},
         [](MainComponent& m) {
             auto& button = m.timelinePanel.getTransportBar().getMetronomeButton();
             button.triggerClick();
             sayAfterClick(m, "Metronome", [safe = juce::Component::SafePointer<juce::Button>(&button)] {
                 return safe != nullptr && safe->getToggleState();
             });
             return true;
         }},
        {AppCommands::setSongKey,
         "Set Song Key",
         "Open the song key picker in the transport bar",
         "Transport",
         "setSongKey",
         {},
         openOnceShown(
             [](MainComponent& shown) { shown.timelinePanel.getTransportBar().getSongKeyField().openPicker(); })},
        {AppCommands::transportReturnToStart,
         "Return to Start",
         "Locate the transport to beat 0",
         "Transport",
         "transportReturnToStart",
         {},
         [](MainComponent& m) {
             return glidedJump(m, synth::locateTransportTracked(m.audioEngine.getTransport(), m.transportNudge_, 0.0));
         }},
        // Cursor moves and loop-locator jumps. Nudges accumulate through transportNudge_ so
        // several firing inside one audio block (a jog wheel) don't lose steps; see TransportNudge.h.
        {AppCommands::transportNudgeBackBeat,
         "Move Cursor Back (Beat)",
         "Move the transport cursor back one beat",
         "Transport",
         "transportNudgeBackBeat",
         {},
         [](MainComponent& m) {
             return synth::nudgeTransportCursor(m.audioEngine.getTransport(), m.transportNudge_, -1.0);
         }},
        {AppCommands::transportNudgeForwardBeat,
         "Move Cursor Forward (Beat)",
         "Move the transport cursor forward one beat",
         "Transport",
         "transportNudgeForwardBeat",
         {},
         [](MainComponent& m) {
             return synth::nudgeTransportCursor(m.audioEngine.getTransport(), m.transportNudge_, 1.0);
         }},
        {AppCommands::transportNudgeBackBar,
         "Move Cursor Back (Bar)",
         "Move the transport cursor back one bar",
         "Transport",
         "transportNudgeBackBar",
         {},
         [](MainComponent& m) {
             return synth::nudgeTransportCursorBars(m.audioEngine.getTransport(), m.transportNudge_, -1.0);
         }},
        {AppCommands::transportNudgeForwardBar,
         "Move Cursor Forward (Bar)",
         "Move the transport cursor forward one bar",
         "Transport",
         "transportNudgeForwardBar",
         {},
         [](MainComponent& m) {
             return synth::nudgeTransportCursorBars(m.audioEngine.getTransport(), m.transportNudge_, 1.0);
         }},
        {AppCommands::transportJumpToLoopStart,
         "Jump to Loop Start",
         "Locate the transport to the loop start (no-op without a loop range)",
         "Transport",
         "transportJumpToLoopStart",
         {},
         [](MainComponent& m) {
             return glidedJump(m, synth::jumpToLoopLocator(m.audioEngine.getTransport(), m.transportNudge_, false));
         }},
        {AppCommands::transportJumpToLoopEnd,
         "Jump to Loop End",
         "Locate the transport to the loop end (no-op without a loop range)",
         "Transport",
         "transportJumpToLoopEnd",
         {},
         [](MainComponent& m) {
             return glidedJump(m, synth::jumpToLoopLocator(m.audioEngine.getTransport(), m.transportNudge_, true));
         }},
        // Jump to the next/previous timeline marker relative to the current position, using
        // the same transportNudge_ accumulate state as the cursor moves above (see MarkerJump.h) so
        // repeated presses step marker-by-marker even before the audio thread applies the first jump.
        {AppCommands::transportJumpToNextMarker,
         "Jump to Next Marker",
         "Locate the transport to the next timeline marker (no-op past the last one)",
         "Transport",
         "transportJumpToNextMarker",
         {},
         [](MainComponent& m) {
             return glidedJump(m, synth::jumpToAdjacentMarker(m.audioEngine.getTransport(), m.transportNudge_,
                                                              markerBeats(m.getTimelineDoc()), true));
         }},
        {AppCommands::transportJumpToPreviousMarker,
         "Jump to Previous Marker",
         "Locate the transport to the previous timeline marker (no-op before the first one)",
         "Transport",
         "transportJumpToPreviousMarker",
         {},
         [](MainComponent& m) {
             return glidedJump(m, synth::jumpToAdjacentMarker(m.audioEngine.getTransport(), m.transportNudge_,
                                                              markerBeats(m.getTimelineDoc()), false));
         }},
        {AppCommands::editTempoAtPlayhead,
         "Tempo / Time Signature Change at Playhead",
         "Set the tempo or time signature from the playhead's bar on",
         "Transport",
         "transportEditTempoAtPlayhead",
         {},
         openOnceShown([](MainComponent& shown) { shown.timelinePanel.getRuler().openTempoEditorAtPlayhead(); })},
        {AppCommands::transportMetronomeOptions,
         "Metronome Options",
         "Open the metronome's options: click volume, sound, accent, only while recording, half beats",
         "Transport",
         "transportMetronomeOptions",
         {},
         openOnceShown([](MainComponent& shown) { shown.timelinePanel.getTransportBar().openMetronomeOptions(); })},
        {AppCommands::toggleTempoLane,
         "Show / Hide Tempo Lane",
         "Open or fold the tempo lane under the ruler, where tempo jumps and ramps are drawn",
         "Transport",
         "transportToggleTempoLane",
         {},
         openOnceShown([](MainComponent& shown) { shown.timelinePanel.getTempoLane().toggleOpen(); })},
    };
    const auto punchRows = buildPunchRows<MainComponent::CommandSpec>();
    rows.insert(rows.end(), punchRows.begin(), punchRows.end());
    const auto tapRows = buildTapAndTimeRows<MainComponent::CommandSpec>();
    rows.insert(rows.end(), tapRows.begin(), tapRows.end());
    return rows;
}

// ---- A closed timeline says so (docs/layout/chrome.md#toast): a key that changes something only the timeline shows
// (the grid, the selected track, the loop) toasts what it did, with a button that opens the timeline.
// A popped-out timeline is on screen in its own window, so it is told plainly like a docked one.
void MainComponent::showTimelineMessage(const juce::String& message) {
    if (!isTimelineReachable() && !bottomDock.getTimelineHost().isDetached())
        toastHiddenTimeline(message);
    else if (toast_)
        toast_->show(synth::ToastSurface::timeline, message);
}

void MainComponent::toastHiddenTimeline(const juce::String& message) {
    if (isTimelineReachable() || bottomDock.getTimelineHost().isDetached() || !toast_)
        return;
    toast_->show(
        synth::ToastSurface::canvas, message, "Show timeline",
        [safe = juce::Component::SafePointer(this)] {
            if (safe != nullptr)
                safe->showBottomDockTab(synth::ui::BottomDockComponent::Tab::Timeline);
        },
        "Open the timeline");
}
