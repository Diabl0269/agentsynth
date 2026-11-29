#pragma once

#include "TestMode/TestModeCommands.h"

// TestModeTestInput.h: `testInput` (docs/development/test-mode.md#test-input). The silent
// audio device offers two input channels that carry silence; `testInput {file, channel?, loop?}` plays a WAV file into
// one of them as if a microphone heard it, `{stop: true}` returns it to silence and `{wait: "playing"|"finished"}`
// (alone or with `file`) answers once it is.
namespace synth::testmode {

/** Adds testInput. */
void registerTestInputCommands(CommandTable& table);

} // namespace synth::testmode
