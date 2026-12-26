#pragma once

// The Drum Kit's pads: what each of its 32 pad slots plays and on which note, the default kit, and how the table is
// saved. Plain data, message thread only; the audio thread reads a published copy (DrumKitPadVoice.h).

#include "Music/MusicalScale.h"
#include <array>
#include <cstdint>
#include <juce_core/juce_core.h>
#include <optional>

namespace synth::drums {

/** What a pad plays. Kit: the loaded recorded kit's region for the pad's sound, or the built-in drum without one.
    BuiltIn: the synthesized drum. File: an audio file. Instrument: a module elsewhere in the patch (stored only). */
enum class PadKind { Kit, BuiltIn, File, Instrument };

inline constexpr int kMaxPads = 32; // always 32 slots: the count only decides how many the card shows
inline constexpr int kMinPads = 4;
inline constexpr int kPadStep = 4;
inline constexpr int kDefaultPadCount = 8;
inline constexpr int kNoSound = -1;

struct Pad {
    PadKind kind = PadKind::BuiltIn;
    /** The General MIDI note whose built-in drum this pad plays (a pedal hat is 44, a ride 51, each tom its own
        pitch), or kNoSound. Also the drum's group for the old group parameters and the recorded kit's region. */
    int sound = kNoSound;
    /** The MIDI note that plays the pad: what a key, a clip or a controller sends to strike it (a drum map's input
        note). It never changes the pitch the drum makes; Tune does. */
    int note = 60;
    juce::String name;
    juce::String file;           // PadKind::File: absolute path
    juce::String instrumentUuid; // PadKind::Instrument: the module it plays
    int instrumentPitch = 60;
    /** Whether this pad moves with the song key while the kit does (saved only when false). */
    bool followsKey = true;
    /** PadKind::File: the note the file was recorded at, -1 when nobody knows it (the pad then stays put). */
    int root = -1;
    /** An opaque ARGB the person picked; 0: the colour of the slot's own drum, whatever the pad plays now. */
    std::uint32_t colour = 0;
    bool shown = true;
    /** Shown again by Show all, whose second press hides exactly these pads again; saved only when true. */
    bool revealed = false;

    bool operator==(const Pad& o) const {
        return kind == o.kind && sound == o.sound && note == o.note && name == o.name && file == o.file &&
               instrumentUuid == o.instrumentUuid && instrumentPitch == o.instrumentPitch && colour == o.colour &&
               shown == o.shown && revealed == o.revealed && followsKey == o.followsKey && root == o.root;
    }
    bool operator!=(const Pad& o) const { return !(*this == o); }
};

struct PadTable {
    std::array<Pad, kMaxPads> pads;
    int count = kDefaultPadCount;
    /** The scale the pad Tune knobs land on: the song key while `tuneFollowsSong`, else `tuneKey` (none: every
        semitone). Only the card's Tune knob reads it; the sound is the same whatever it says. */
    bool tuneFollowsSong = false;
    std::optional<synth::MusicalScale> tuneKey;

    bool sameTuneScale(const PadTable& o) const { return tuneFollowsSong == o.tuneFollowsSong && tuneKey == o.tuneKey; }
};

/** Pad `index` (0-based) as a new kit has it: 1-20 play the General MIDI kit, 21-32 are free notes with no sound. */
Pad defaultPad(int index);
PadTable defaultPadTable();

/** 4..32 in steps of 4 (rounded up). */
int clampPadCount(int count) noexcept;

/** The built-in sound a never-used free pad gets when the count first shows it (kNoSound for any other pad). */
int revealSoundFor(int index) noexcept;

/** The built-in sounds a pad can play (the General MIDI drums of pads 1-20), in pad order. */
const std::array<int, 20>& builtInSounds() noexcept;
/** "Snare" for 38; empty for kNoSound or a note with no built-in drum. */
juce::String soundName(int sound);

/** "D1" for 38 (middle C is C3). */
juce::String noteName(int note);
/** The note a typed "D1", "c#2" or "38" means, nullopt for anything else or outside 0..127. */
std::optional<int> parseNote(const juce::String& text);

/** The note a file name ends in or carries as a word of its own ("vox A#3" is 70), -1 for none. A bare number is
    never a note. */
int rootNoteInName(const juce::String& fileStem);

/** True for the closed and pedal hats, which choke every open hat. */
inline bool chokesOpenHat(int sound) noexcept { return sound == 42 || sound == 44; }
inline bool isOpenHat(int sound) noexcept { return sound == 46; }

/** Pad table <-> the node state keys "padCount", "pads" (an array of 32 objects) and "padFiles" (32 paths, empty
    for a pad with no file; a flat list so the project bundle can rewrite them). */
void writePadState(const PadTable& table, juce::DynamicObject& state);
/** False (leaving `table` alone) when `state` holds no pad table: a project saved before pads existed. Every value
    is clamped. */
bool readPadState(const juce::DynamicObject& state, PadTable& table);

} // namespace synth::drums
