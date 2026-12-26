#pragma once

#include "AudioEngine/AudioEngine.h"
#include "Metronome.h"
#include "Mixer/MasterLoudness.h"
#include "SoundBrowser/SoundPreviewPlayer.h"
#include <juce_core/juce_core.h>

namespace synth {

// Small RAII guards shared by every offline-render session (BounceSession, StemSession) that
// drives an AudioEngine's graph through OfflineTransportDriver. Factored out here rather than
// duplicated per session, per the root CLAUDE.md invariant that a render suspends the
// metronome click, external MIDI and auditions for its whole duration. The other one each session holds is
// MasterLoudnessSuspendGuard (Mixer/MasterLoudness.h): the render's blocks go through the same render
// pass as live sound and must not move the Master column's loudness.

// The metronome is summed POST-graph (AudioEngine::renderPass), so a session that captures exactly
// the graph's own output buffer would otherwise pick the click up. Forces BOTH the user toggle and
// the count-in forced-on flag off for the render and restores them afterwards, on every exit path. The Sounds view's
// preview is summed after the graph the same way, so the guard stops it and keeps it out of the render too.
struct MetronomeForceOffGuard {
    MetronomeForceOffGuard(Metronome& metronomeIn, soundbrowser::SoundPreviewPlayer& previewIn) noexcept
        : metronome(metronomeIn)
        , preview(previewIn)
        , savedEnabled(metronomeIn.isEnabled())
        , savedForcedOn(metronomeIn.isForcedOn()) {
        metronome.setEnabled(false);
        metronome.setForcedOn(false);
        preview.stop();
        preview.setSuspended(true);
    }
    ~MetronomeForceOffGuard() noexcept {
        metronome.setEnabled(savedEnabled);
        metronome.setForcedOn(savedForcedOn);
        preview.setSuspended(false);
    }

    Metronome& metronome;
    soundbrowser::SoundPreviewPlayer& preview;
    bool savedEnabled;
    bool savedForcedOn;

    JUCE_DECLARE_NON_COPYABLE(MetronomeForceOffGuard)
};

// Real hardware MIDI keeps arriving on its own driver thread throughout an offline render — there
// is no device callback to suspend it from, so this closes that hole alongside
// suspendDeviceCallback/resumeDeviceCallback. See AudioEngine::suspendExternalMidi()'s comment.
struct ExternalMidiSuspendGuard {
    explicit ExternalMidiSuspendGuard(AudioEngine& engineIn) noexcept
        : engine(engineIn) {
        engine.suspendExternalMidi();
    }
    ~ExternalMidiSuspendGuard() noexcept { engine.resumeExternalMidi(); }

    AudioEngine& engine;

    JUCE_DECLARE_NON_COPYABLE(ExternalMidiSuspendGuard)
};

// A soloed EQ band or a suggestion being tried out is for the person listening, not for the file.
struct AuditionSuspendGuard {
    explicit AuditionSuspendGuard(TransportService& transportIn) noexcept
        : transport(transportIn) {
        transport.suspendAuditions();
    }
    ~AuditionSuspendGuard() noexcept { transport.resumeAuditions(); }

    TransportService& transport;

    JUCE_DECLARE_NON_COPYABLE(AuditionSuspendGuard)
};

} // namespace synth
