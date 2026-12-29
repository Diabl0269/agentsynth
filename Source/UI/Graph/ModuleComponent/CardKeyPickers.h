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

/** A hovered key plays the default sound, held back while the transport runs; `resolveTarget` stays the caller's. */
void wireDefaultKeyAudition(KeyAuditioner& auditioner, AudioEngine& engine, juce::ApplicationProperties* props);

/** An edit runner that makes one undo step of whatever `edit` writes to the graph's parameters. */
std::function<void(const std::function<void()>& edit)> oneUndoStep(GraphEditor& editor);

/** Shows the Song key switch against the project's song key and, the first time, wires it (nothing on other cards). */
void pollPitchKeyPill(ModuleComponent& card, GraphEditor& editor);

/** What the ring of `paramId` shows of `signal`: on the pitch a Song key switch keeps in key, the landed movement. */
float landedModSignal(const ModuleComponent& card, const juce::String& paramId, float signal);

} // namespace synth::ui
