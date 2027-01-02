#pragma once

// A card's side of its key pickers: how a hovered key is heard, how a pick is recorded, and the Song key switch's tie
// to the project. docs/modules/pitch-in-key.md#the-switch.

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>

class AudioEngine;
class GraphEditor;
class ModuleComponent;

namespace synth::ui {

class KeyAuditioner;
class PitchKeyPill;

/** A hovered key plays the default sound, held back while the transport runs; `resolveTarget` stays the caller's. */
void wireDefaultKeyAudition(KeyAuditioner& auditioner, AudioEngine& engine, juce::ApplicationProperties* props);

/** The same for a card in `editor`, with the app's own settings. */
void wireCardKeyAudition(KeyAuditioner& auditioner, GraphEditor& editor);

/** An edit runner that makes one undo step of whatever `edit` writes to the graph's parameters. */
std::function<void(const std::function<void()>& edit)> oneUndoStep(GraphEditor& editor);

/** The card's Song key switch, or null on a card without one. */
PitchKeyPill* pitchKeyPillOf(const ModuleComponent& card);

/** Shows the Song key switch against the project's song key and, the first time, wires it (nothing on other cards). */
void pollPitchKeyPill(ModuleComponent& card, GraphEditor& editor);

/** How far a full cable (1) moves `paramId`, as a share of its knob's travel: 1 for every parameter but the pitch of a
 *  Song key switch (a cable into Coarse moves 12 of its 24 semitones). */
float modRingTravel(const ModuleComponent& card, const juce::String& paramId);

/** Where `signal` moves `paramId`, as a share of its knob's travel: on the pitch a Song key switch keeps in key, the
 *  landed movement. */
float landedModSignal(const ModuleComponent& card, const juce::String& paramId, float signal);

} // namespace synth::ui
