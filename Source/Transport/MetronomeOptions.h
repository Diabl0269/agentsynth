#pragma once

// MetronomeOptions.h -- the metronome click's options, apart from the generator so the transport bar can hold them
// without including the audio class.

namespace synth {

// The click's voices, in the order the options popover lists them. Beep is the original sine click.
enum class ClickSound { Beep = 0, Wood, Tick, Soft };
constexpr int kClickSoundCount = 4;
const char* clickSoundName(ClickSound sound) noexcept;

// How the click sounds and when it plays. App settings, not graph parameters: persisted by the transport bar next to
// `timelineMetronomeEnabled` and applied to the engine's Metronome with `Metronome::setOptions`.
struct MetronomeOptions {
    static constexpr float kMaxVolume = 1.5f; // 1.0 is the original click level; the slider runs 0 to 150 %
    float volume = 1.0f;
    ClickSound sound = ClickSound::Beep;
    bool accentFirstBeat = true;     // off: beat 1 sounds like every other beat
    bool onlyWhileRecording = false; // on: silent on plain Play, clicks while a take records (and in the count-in)
    bool halfBeat = false;           // on: a softer click between every two beats
};

} // namespace synth
