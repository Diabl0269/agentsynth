#pragma once

#include "AI/AIProvider.h"
#include <memory>

// TestModeScriptedProvider.h: a stand-in for the hosted AI service in a test-mode launch, with no network (the
// `aiServer` command, docs/development/test-mode.md#aianswer): a hosted provider whose answers are the ones asked for,
// so the sign-in gate, the notices and a song build can be driven through their real paths.
namespace synth::testmode {

// Read each time an answer is given, so a later `aiServer` changes what a retry gets.
struct ScriptedAnswers {
    juce::String mode = "ok"; // ok, network, server, quota, auth, stall (never answers)
    bool hosted = true;       // false stands in for a local model
    juce::String text = "I added a Distortion after the bass oscillator and set Drive to 40%.";
    juce::StringArray texts; // when set: request N answers texts[N] (the last one repeats) instead of `text`
    int delayMs = 700;       // how long an answer takes: long enough to see the thinking row
    size_t requestsSeen = 0; // how many requests `texts` has answered
    int songStepMs = 0;      // above 0: a build streams its steps, each this long, and ends in a song (ScriptedSong)
    juce::String songChange = "keys"; // what a change to it answers: keys (2 uses), free, nothing, refused
};

std::unique_ptr<AIProvider> makeScriptedProvider(std::shared_ptr<ScriptedAnswers> answers);

} // namespace synth::testmode
