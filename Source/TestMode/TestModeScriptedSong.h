#pragma once

#include "AI/AIProvider.h"
#include <juce_events/juce_events.h>
#include <memory>
#include <vector>

// TestModeScriptedSong.h: the song routes of the scripted server (`aiServer {songStepMs, songChange}`,
// docs/development/test-mode.md#aianswer): a build that streams its steps and ends in a song that plays, and a change
// asked for while it runs, with the two streams ending in the order the hosted service ends them.
namespace synth::testmode {

struct ScriptedAnswers;

class ScriptedSong : private juce::Timer {
public:
    explicit ScriptedSong(std::shared_ptr<ScriptedAnswers> answers);
    ~ScriptedSong() override;

    static juce::String planAnswer();
    /** The answer to POST /v1/song/build/cancel: fewer uses than either build's price. */
    static juce::String cancelAnswer(const juce::String& buildId);
    /** The answer to POST /v1/song/change for the scripted `songChange`. */
    juce::String changeAnswer() const;
    void build(AIProvider::RequestId id, AIProvider::StreamLineCallback onLine,
               AIProvider::CompletionCallback finished);
    void buildChange(AIProvider::RequestId id, AIProvider::StreamLineCallback onLine,
                     AIProvider::CompletionCallback finished);
    /** Closes that stream, as the server does when the app hangs up. */
    void cancel(AIProvider::RequestId id);

private:
    struct Stream {
        AIProvider::RequestId id;
        AIProvider::StreamLineCallback onLine;
        AIProvider::CompletionCallback finished;
        juce::StringArray tracks, steps;
        juce::String buildId;
        int reused = 0; // steps taken from the first song: done as soon as the stream opens
        bool darker = false;
        int next = -1; // -1: nothing sent yet
        bool running = false;
    };
    // Shared, so a stream the app closes from inside one of its own lines stays alive until that line returns.
    using Slot = std::shared_ptr<Stream>;
    void open(Slot& slot, Stream stream);
    static void sendOpening(const Slot& slot);
    void timerCallback() override;
    static void finish(Slot& slot, const juce::String& lastLine);

    std::shared_ptr<ScriptedAnswers> answers_;
    Slot first_, change_;
};

} // namespace synth::testmode
