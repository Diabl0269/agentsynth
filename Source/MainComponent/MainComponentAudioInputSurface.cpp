// Concern: the engine-backed TrackAudioInputSurface the routing pane's audio Input row reads.
#include "MainComponent/MainComponentAudioInputSurface.h"

#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/LiveHumMonitor.h"
#include "Mixer/TrackChannelLink.h"

namespace synth::maincomponent {

AudioInputSurface::AudioInputSurface(AudioEngine& engine, const synth::TimelineDoc& doc,
                                     std::function<void()> openAudioSettings)
    : engine_(engine)
    , doc_(doc)
    , openAudioSettings_(std::move(openAudioSettings)) {}

synth::AudioInputStatus AudioInputSurface::getAudioInputStatus() { return engine_.getAudioInputInfo(); }

float AudioInputSurface::readInputPeak(int channel) { return engine_.readInputPeak(channel); }

void AudioInputSurface::enableDeviceInputs() { engine_.enableDeviceInputs(); }

void AudioInputSurface::setDeviceInputsUsed(int firstJack, int numJacks, bool used) {
    engine_.setDeviceInputsUsed(firstJack, numJacks, used);
}

// A plugin has no Audio tab (its host owns the device), so nothing opens there.
void AudioInputSurface::openAudioSettings() {
    if (!engine_.isHosted() && openAudioSettings_)
        openAudioSettings_();
}

bool AudioInputSurface::trackHasMixerChannel(synth::TrackId id) {
    return synth::resolveTrackChannelLink(engine_.getGraph(), doc_, id).hasChannel;
}

synth::ui::VoiceMonitorInfo AudioInputSurface::getVoiceMonitorInfo(synth::TrackId id) {
    const auto& hum = engine_.getLiveHumMonitor();
    return {hum.soundingPitch(id), hum.noteOnCount(id), hum.suggestedVoiceKey(id)};
}

void AudioInputSurface::clearVoiceKeyWeights(synth::TrackId id) {
    engine_.getLiveHumMonitor().clearVoiceKeyWeights(id);
}

std::optional<synth::MusicalScale> AudioInputSurface::getSongKey() {
    return engine_.getTransport().getDocumentState().songKey;
}

// Set on the transport like the Key field's pick: the transport poll records it as one undo step.
void AudioInputSurface::setSongKey(const std::optional<synth::MusicalScale>& key) {
    engine_.getTransport().setSongKey(key);
}

} // namespace synth::maincomponent
