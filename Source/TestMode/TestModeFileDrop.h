#pragma once

#include "TestMode/TestModeCommands.h"

// TestModeFileDrop.h: the test-mode stand-ins for bringing a file in from outside the app
// (docs/development/test-mode.md). Message thread only.
namespace synth::testmode {

/** Adds dropFiles, midiFilePick and menuCommand. */
void registerFileDropCommands(CommandTable& table);

} // namespace synth::testmode
