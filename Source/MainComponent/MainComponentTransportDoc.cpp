// MainComponentTransportDoc.cpp — MainComponent's handling of the transport state a project persists
// (tempo, time signature, loop): the debounced poll that turns transport edits into undo steps, and
// applying a just-loaded bundle's values. MainComponent is declared in MainComponent.h; the rest of its
// implementation lives in the sibling MainComponent*.cpp units next to this one.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"

namespace {
// A tempo or loop drag changes the value every tick; one undo step is recorded only once the value has
// stopped moving for this long.
constexpr juce::uint32 kTransportEditDebounceMs = 300;
} // namespace

// The transport is edited from several places (tempo field, tap tempo, time signature, ruler loop drag,
// MIDI Remote) that never touch the undo manager, so the edits are found by comparing the requested state
// against the last recorded one on the timer tick. The requested state (getDocumentState), not the audio
// snapshot, is what is compared: the snapshot lags a tick and never moves without an audio device. Skipped
// during a bounce, which sets the loop temporarily and restores it, so that is never an edit.
void MainComponent::pollTransportEdits(juce::uint32 nowMs) {
    if (isBounceInProgress_)
        return;

    auto& transport = audioEngine.getTransport();
    const synth::TransportDoc cur = transport.getDocumentState();
    if (cur == committedTransport_) {
        pendingTransport_ = committedTransport_;
        return;
    }
    if (cur != pendingTransport_) {
        pendingTransport_ = cur;
        pendingTransportSinceMs_ = nowMs;
        return;
    }
    if (nowMs - pendingTransportSinceMs_ < kTransportEditDebounceMs)
        return;

    recordTransportStep(cur);
}

// The lambda is what undo/redo run: it applies the state and moves the baseline with it, so the
// restore is not seen by the next poll as a fresh edit. A loop switched by undo or redo says so on a closed
// timeline, as the Loop key does: the bar is off screen, so the restore would otherwise change nothing anyone sees.
void MainComponent::recordTransportStep(const synth::TransportDoc& cur) {
    // Taps come about half a second apart, longer than the debounce, so each would be a step of its own. A step from
    // the series whose step is still the latest one joins it instead: one Cmd+Z undoes the whole series.
    const int tapSeries = timelinePanel.getTransportBar().takeTapSeriesId();
    auto tempoOnly = committedTransport_;
    tempoOnly.bpm = cur.bpm;
    tempoOnly.changes = cur.changes;
    const bool joinTapSeries = tapSeries != 0 && tapSeries == lastTapStep_.first &&
                               undoManager.getEditSerial() == lastTapStep_.second && tempoOnly == cur;
    undoManager.recordTransportChange(
        [this](const synth::TransportDoc& doc) {
            const bool loopWas = audioEngine.getTransport().getDocumentState().loopEnabled;
            audioEngine.getTransport().applyDocumentState(doc);
            if (doc.loopEnabled != loopWas)
                toastHiddenTimeline(doc.loopEnabled ? "Loop on" : "Loop off");
            committedTransport_ = doc;
            pendingTransport_ = doc;
        },
        committedTransport_, cur, joinTapSeries);
    committedTransport_ = cur;
    lastTapStep_.first = tapSeries;
    lastTapStep_.second = undoManager.getEditSerial();
}

// An AI edit's tempo: applied and recorded at once (no debounce) as a transport undo step, inside the edit's
// undo group. `changed` reports whether the tempo actually moved. Folds any still-pending tempo edit into the
// same step, since the baseline it is measured against is the last recorded state.
bool MainComponent::setTempoAsUndoStep(double bpm, bool& changed) {
    auto& transport = audioEngine.getTransport();
    if (!transport.setBpm(bpm))
        return false;
    const synth::TransportDoc cur = transport.getDocumentState();
    changed = cur != committedTransport_;
    recordTransportStep(cur);
    pendingTransport_ = cur;
    return true;
}

// The AI's song key, recorded exactly like setTempoAsUndoStep (see there).
bool MainComponent::setSongKeyAsUndoStep(const std::optional<synth::MusicalScale>& key, bool& changed) {
    auto& transport = audioEngine.getTransport();
    transport.setSongKey(key);
    const synth::TransportDoc cur = transport.getDocumentState();
    changed = cur != committedTransport_;
    recordTransportStep(cur);
    pendingTransport_ = cur;
    return true;
}

// Opening a project applies its transport and rebases the baseline in the same step, so the load itself
// is never seen as an edit (it must leave the document clean).
void MainComponent::applyLoadedTransport(const synth::TransportDoc& loaded) {
    audioEngine.getTransport().applyDocumentState(loaded);
    committedTransport_ = loaded;
    pendingTransport_ = loaded;
}
