// Concern: recording by playing. The plan is made when Play is pressed (which tracks, which files, where the take
// begins and ends: Transport/PunchRoll.h), the captures start shortly before the range so its first instant is in them,
// and the commits cut them to it. A take that never reached the range commits nothing, so cancelling is the same call
// as ending.

#include "MainComponentPunchRecord.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "Timeline/MidiTakeLog.h"
#include "Transport/BarSpan.h"
#include "Transport/PunchRoll.h"
#include "UI/Chrome/StatusBarComponent.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <algorithm>
#include <tuple>

namespace {

using AudioTake = synth::maincomponent::AudioTake;
using Position = synth::TransportService::PositionSnapshot;

// How long before the range the captures start: well over one 10 Hz tick, so a busy moment cannot make them late.
constexpr double kCaptureLeadSeconds = 2.0;
// Ticks to wait for a Play that was pressed to roll before giving the plan up (no audio device, say).
constexpr int kTicksToStart = 10;
constexpr double kSameBeat = 1.0e-6;

// Everything the plan was made from. Before the range any change makes a new plan; inside it the take runs on.
struct Basis {
    synth::TransportDoc transport;
    std::vector<std::tuple<synth::TrackId, synth::AudioInputChoice, synth::TakeLaneId, juce::String, int>> armed;
    bool operator==(const Basis& other) const { return transport == other.transport && armed == other.armed; }
};

} // namespace

struct MainComponentPunchRecord::State {
    bool planned = false;   // a range is ahead or being recorded
    bool capturing = false; // the captures run
    bool inside = false;    // the playhead has reached the range
    bool pastOut = false;   // and left it again: only the input's latency is still to come in
    bool wrapped = false;   // the loop wrap the plan waits for has happened
    bool looked = false;    // `basis` has been judged for this roll
    bool done = false;      // this roll has had its take, or Record was pressed by hand
    int ticksStopped = 0;
    synth::PunchRoll roll;
    Basis basis;
    std::vector<AudioTake> takes;
    std::vector<synth::MidiRecorder::TakeTarget> midiTargets;
    double lastBeat = 0.0;
    std::uint32_t locateCount = 0;
};

using State = MainComponentPunchRecord::State;

namespace {

synth::PunchLoop loopOf(const synth::TransportDoc& doc) {
    return {doc.loopEnabled, doc.loopStartBeat, doc.loopEndBeat};
}

double secondsBetween(const synth::TempoMapData& map, double from, double to) {
    return map.secondsFromBeat(to) - map.secondsFromBeat(from);
}

// Seconds played since the range ended, over the loop's wrap when the playhead is back before the end.
double secondsPastOut(const State& s, double beat, const synth::TempoMapData& map) {
    if (beat >= s.roll.outBeat)
        return secondsBetween(map, s.roll.outBeat, beat);
    const auto loop = loopOf(s.basis.transport);
    return secondsBetween(map, s.roll.outBeat, loop.endBeat) + secondsBetween(map, loop.startBeat, beat);
}

// Moves the plan's phase on to where the playhead is now. A short range can begin and end between two ticks.
void followPlayhead(State& s, double beat) {
    if (beat < s.lastBeat - kSameBeat) {
        if (s.roll.afterWrap && !s.wrapped)
            s.wrapped = true;
        else
            s.inside = s.pastOut = true;
    }
    if (!s.roll.afterWrap || s.wrapped)
        s.inside = s.inside || beat >= s.roll.entryBeat;
    s.pastOut = s.pastOut || (s.inside && beat >= s.roll.outBeat);
}

// Inside the range the take keeps the range it began with, unless punch went off or a new loop end cuts it short.
bool endsEarly(const State& s, const synth::TransportDoc& now) {
    const auto loop = loopOf(now);
    const bool loopChanged =
        now.loopEnabled != s.basis.transport.loopEnabled || now.loopEndBeat != s.basis.transport.loopEndBeat;
    return !now.punching() || (loopChanged && loop.on && loop.endBeat < s.roll.outBeat);
}

} // namespace

struct MainComponentPunchRecord::Steps {
    static State& state(MainComponent& mc) {
        if (mc.punchRecord_ == nullptr)
            mc.punchRecord_ = std::make_shared<State>();
        return *static_cast<State*>(mc.punchRecord_.get());
    }

    static Basis basisOf(MainComponent& mc) {
        Basis basis;
        basis.transport = mc.audioEngine.getTransport().getDocumentState();
        for (const auto& track : mc.timelineDoc.getTracks())
            if (track.armed && (track.kind == synth::TrackKind::Audio || track.kind == synth::TrackKind::Midi))
                basis.armed.emplace_back(track.id, track.audioInput, mc.timelinePanel.recordLaneFor(track.id),
                                         track.midiInputId, track.midiInputChannel);
        return basis;
    }

    static std::vector<synth::MidiRecorder::TakeTarget> midiTargets(MainComponent& mc) {
        synth::TrackId everyInput;
        for (const auto& track : mc.timelineDoc.getTracks())
            if (!everyInput.isValid() && track.armed && track.kind == synth::TrackKind::Midi &&
                track.recordsEveryMidiInput())
                everyInput = track.id;
        return mc.collectMidiTakeTargets(everyInput);
    }

    // Looks at the song as it is now and, when the range is ahead (or under the playhead), waits for it. Says why when
    // playing will record nothing, so a lit Punch button never fails in silence.
    static void plan(MainComponent& mc, const Position& position) {
        auto& s = state(mc);
        auto basis = basisOf(mc);
        s = State();
        s.looked = true;
        s.lastBeat = position.ppq;
        s.locateCount = position.locateCount;
        s.basis = std::move(basis);
        const auto& doc = s.basis.transport;
        if (mc.timelinePanel.getTransportBar().getRecordButton().getToggleState()) {
            s.done = true; // recording by hand already
            return;
        }
        if (!doc.punching())
            return;
        if (s.basis.armed.empty()) {
            mc.statusBar.showMessage("Punch is on, but no track is armed - nothing will record");
            return;
        }
        const auto roll = synth::punchRollFrom(position.ppq, loopOf(doc), doc.punchStartBeat, doc.punchEndBeat, true);
        if (!roll) {
            mc.statusBar.showMessage("Punch is on, but the playhead is past the punch range - nothing will record");
            return;
        }
        juce::String notice;
        if (!mc.resolveAudioTakes(s.takes, notice)) {
            s.done = true; // it said why
            return;
        }
        s.midiTargets = midiTargets(mc);
        if (s.takes.empty() && s.midiTargets.empty()) {
            mc.statusBar.showMessage(notice);
            return;
        }
        s.roll = *roll;
        s.planned = true;
        mc.audioEngine.setRecordingEngaged(true); // an Auto-monitored input is heard through the lead-in
        mc.timelinePanel.getTransportBar().setRecordingWaiting();
        if (notice.isEmpty() && position.ppq < s.roll.entryBeat)
            notice = "Punch is on: recording starts at bar " +
                     synth::bars::positionText(mc.audioEngine.getTransport().getTempoMap(), s.roll.entryBeat, false);
        if (notice.isNotEmpty())
            mc.statusBar.showMessage(notice);
        startCapturesWhenNear(mc, position);
    }

    static void startCapturesWhenNear(MainComponent& mc, const Position& position) {
        auto& s = state(mc);
        const auto& map = mc.audioEngine.getTransport().getTempoMap();
        if (s.capturing ||
            synth::secondsToPunchEntry(s.roll, position.ppq, loopOf(s.basis.transport), map) > kCaptureLeadSeconds)
            return;
        for (auto& take : s.takes) {
            take.punchStartBeat = s.roll.entryBeat;
            take.punchOutBeat = s.roll.outBeat;
            take.onePass = true;
            take.startsBeforeWrap = s.roll.afterWrap;
        }
        if (!s.takes.empty() && !mc.startAudioTakes(s.takes, s.roll.entryBeat, position.sampleRate, position.bpm)) {
            s.planned = false; // it said why and put the button back
            s.done = true;
            return;
        }
        if (!s.midiTargets.empty()) {
            synth::PunchWindow window{s.roll.entryBeat, s.roll.outBeat,
                                      60.0 / (position.bpm > 0.0 ? position.bpm : 120.0), true};
            window.onlyPass = s.roll.afterWrap ? 1 : 0;
            mc.midiRecorder.startRecording(s.midiTargets, s.roll.entryBeat, window);
        }
        s.capturing = true;
        mc.countUsage(synth::telemetry::Feature::TimelineUsed);
    }

    // The one way out. Audio and MIDI takes of one roll are one thing to undo.
    static void finish(MainComponent& mc) {
        auto& s = state(mc);
        if (!s.planned)
            return;
        s.planned = false;
        s.done = true;
        if (s.capturing) {
            const AppUndoManager::ScopedUndoGroup oneStep(mc.undoManager);
            mc.commitAudioRecording();
            if (mc.midiRecorder.isRecording())
                mc.commitMidiRecording();
        }
        mc.timelinePanel.getTransportBar().setRecordingState(false);
    }

    // The playhead was moved while playing. What was captured since belongs to another place in the song: the MIDI
    // recorder closes at the jump by itself, an audio take is told how much of its end to drop.
    static void finishAtJump(MainComponent& mc, const Position& position) {
        const auto& map = mc.audioEngine.getTransport().getTempoMap();
        const double since = std::max(0.0, secondsBetween(map, position.lastLocateBeat, position.ppq));
        for (auto& take : mc.audioTakes_)
            take.samplesAfterJump = (juce::int64)std::ceil(since * take.captureSampleRate);
        finish(mc);
    }

    static void rollOn(MainComponent& mc, const Position& position) {
        auto& s = state(mc);
        followPlayhead(s, position.ppq);
        auto& bar = mc.timelinePanel.getTransportBar();
        if (!s.inside) {
            if (basisOf(mc) == s.basis)
                startCapturesWhenNear(mc, position);
            else {
                finish(mc);
                s.done = s.looked = false; // a new plan, this same tick
            }
            return;
        }
        if (!s.pastOut) {
            bar.setRecordingState(true);
            startCapturesWhenNear(mc, position);
            if (endsEarly(s, mc.audioEngine.getTransport().getDocumentState()))
                finish(mc);
            return;
        }
        bar.setRecordingState(false);
        int latency = 0;
        for (const auto& take : mc.audioTakes_)
            latency = std::max(latency, take.captureRecordingLatencySamples);
        const double rate = position.sampleRate > 0.0 ? position.sampleRate : 44100.0;
        if (secondsPastOut(s, position.ppq, mc.audioEngine.getTransport().getTempoMap()) >= (double)latency / rate)
            finish(mc);
    }
};

void MainComponentPunchRecord::playPressed(MainComponent& mc) {
    auto& transport = mc.audioEngine.getTransport();
    if (transport.refusesUser() || mc.isBounceInProgress_)
        return;
    auto position = transport.getDisplaySnapshot();
    end(mc);
    // The play just posted is not in the snapshot yet, so a stop seen on the next tick is not this roll ending.
    mc.wasTransportPlaying_ = position.playing;
    Steps::plan(mc, position);
}

void MainComponentPunchRecord::tick(MainComponent& mc) {
    auto& transport = mc.audioEngine.getTransport();
    auto& s = Steps::state(mc);
    const auto position = transport.getDisplaySnapshot();
    if (mc.isBounceInProgress_ || transport.isDisplayHeld()) { // the transport is a render's now, not the user's
        Steps::finish(mc);
        s.done = true;
        return;
    }
    if (!position.playing) {
        if (s.planned && !mc.wasTransportPlaying_ && ++s.ticksStopped <= kTicksToStart)
            return; // Play was just pressed
        Steps::finish(mc);
        s.looked = s.done = false;
        return;
    }
    if (s.looked && position.locateCount != s.locateCount) {
        Steps::finishAtJump(mc, position);
        s.looked = s.done = false;
    }
    if (s.planned)
        Steps::rollOn(mc, position);
    if (!s.planned && !s.done && (!s.looked || !(Steps::basisOf(mc) == s.basis)))
        Steps::plan(mc, position);
    s.lastBeat = position.ppq;
    s.locateCount = position.locateCount;
}

bool MainComponentPunchRecord::recordPressed(MainComponent& mc, bool wantRecording) {
    auto& s = Steps::state(mc);
    if (!s.planned) {
        s.done = s.done || wantRecording;
        s.looked = s.looked || wantRecording;
        return false;
    }
    const bool takeIsOver = s.pastOut; // its button is already off, so this press asks for a new recording
    const bool waiting = !s.inside;
    Steps::finish(mc);
    if (takeIsOver && wantRecording)
        return false;
    mc.audioEngine.setRecordingEngaged(false);
    if (waiting)
        mc.statusBar.showMessage("Punch recording cancelled - it is ready again the next time you press Play");
    return true;
}

void MainComponentPunchRecord::end(MainComponent& mc) { Steps::finish(mc); }

bool MainComponentPunchRecord::isWaiting(const MainComponent& mc) {
    const auto* s = static_cast<const State*>(mc.punchRecord_.get());
    return s != nullptr && s->planned && !s->inside;
}

double MainComponentPunchRecord::stripBeat(const MainComponent& mc, double beat) {
    const auto* s = static_cast<const State*>(mc.punchRecord_.get());
    if (s == nullptr || !s->planned)
        return beat;
    return !s->inside ? s->roll.entryBeat : s->pastOut ? s->roll.outBeat : beat;
}
