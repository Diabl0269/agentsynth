#include "TestMode/TestModeScriptedSong.h"
#include "TestMode/TestModeScriptedProvider.h"
#include <algorithm>
#include <juce_audio_basics/juce_audio_basics.h>

namespace synth::testmode {

namespace {

const juce::StringArray kAllTracks{"Kit", "Bass", "Lead", "Keys"}, kNoKeys{"Kit", "Bass", "Lead"};
constexpr int kBars = 8, kOpeningMs = 60;

bool isFreeChange(const juce::String& change) { return change == "free"; }

juce::String planOf(const juce::StringArray& tracks) {
    juce::StringArray rows;
    for (const auto& name : tracks) {
        const bool kit = name == "Kit";
        rows.add("{\"name\":\"" + name + "\",\"role\":\"" + (kit ? "drums" : name.toLowerCase()) +
                 "\",\"instrument\":\"" + (kit ? "Drum Kit" : "Oscillator") +
                 R"(","sound":"warm","sections":["Intro","Drop"]})");
    }
    return R"({"title":"Night Shift","genre":"Dark techno","bpm":132,"key":"F minor","special":"",)"
           R"("sections":[{"name":"Intro","bars":4,"energy":2,"chords":"Fm","description":"sparse"},)"
           R"({"name":"Drop","bars":4,"energy":5,"chords":"Fm","description":"full"}],"tracks":[)" +
           rows.joinIntoString(",") + R"(],"lanes":[]})";
}

juce::StringArray stepsOf(const juce::StringArray& tracks) {
    juce::StringArray ids;
    for (const auto& name : tracks)
        ids.add("track:" + name);
    for (const auto& name : tracks)
        ids.add("pattern:" + name);
    ids.add("sections");
    ids.add("automation");
    return ids;
}

juce::String stepsJson(const juce::StringArray& ids) {
    juce::StringArray rows;
    for (const auto& id : ids) {
        const auto kind = id.upToFirstOccurrenceOf(":", false, false);
        const auto name = id.fromFirstOccurrenceOf(":", false, false);
        const auto label = kind == "track"      ? name + " sound"
                           : kind == "pattern"  ? "Writing " + name
                           : kind == "sections" ? juce::String("Laying out 2 sections")
                                                : juce::String("Drawing the automation");
        rows.add("{\"id\":\"" + id + "\",\"kind\":\"" + kind + "\",\"label\":\"" + label + "\"}");
    }
    return "[" + rows.joinIntoString(",") + "]";
}

// One track's notes as a MIDI file: `darker` keeps the parts low and empties the last beat of each bar.
juce::String midiOf(const juce::String& track, bool darker) {
    juce::MidiMessageSequence notes;
    constexpr int kTicks = 480;
    auto add = [&notes](double beat, int pitch, double beats) {
        notes.addEvent(juce::MidiMessage::noteOn(1, pitch, (juce::uint8)96), beat * kTicks);
        notes.addEvent(juce::MidiMessage::noteOff(1, pitch), (beat + beats) * kTicks);
    };
    for (int bar = 0; bar < kBars; ++bar) {
        const double at = bar * 4.0;
        for (int beat = 0; beat < (darker ? 3 : 4); ++beat) {
            if (track == "Kit") {
                add(at + beat, 36, 0.25);
                add(at + beat + 0.5, 42, 0.25);
            } else if (track == "Bass") {
                add(at + beat + 0.5, darker ? 29 : 41, 0.4);
            } else if (track == "Lead") {
                add(at + beat, (darker ? 53 : 77) + (beat % 2) * 3, 0.5);
            }
        }
        if (track == "Keys")
            for (const int pitch : {65, 68, 72})
                add(at, pitch, 3.5);
    }
    juce::MidiFile file;
    file.setTicksPerQuarterNote(kTicks);
    file.addTrack(notes);
    juce::MemoryOutputStream bytes;
    file.writeTo(bytes);
    return juce::Base64::toBase64(bytes.getData(), bytes.getDataSize());
}

juce::String doneLine(const juce::StringArray& tracks, bool darker) {
    juce::StringArray ops;
    for (const auto& name : tracks)
        ops.add("{\"op\":\"addInstrumentTrack\",\"name\":\"" + name + "\",\"instrument\":\"" +
                (name == "Kit" ? "Drum Kit" : "Oscillator") + "\"}");
    for (const auto& name : tracks)
        ops.add("{\"op\":\"placeMidiClip\",\"track\":\"" + name + "\",\"startBeat\":0,\"midBase64\":\"" +
                midiOf(name, darker) + "\"}");
    return R"({"type":"done","envelope":{"mode":"merge","nodes":[],"connections":[],"timelineOps":[)" +
           ops.joinIntoString(",") + R"(]},"notes":[],"summary":{"tracks":)" + juce::String(tracks.size()) +
           R"(,"sections":2,"bars":8,"seconds":15}})";
}

juce::String stepLine(const juce::String& id, const char* status, bool reused = false) {
    return "{\"type\":\"step\",\"id\":\"" + id + "\",\"status\":\"" + status + "\"" +
           (reused ? R"(,"reused":true,"ms":0})" : "}");
}

} // namespace

ScriptedSong::ScriptedSong(std::shared_ptr<ScriptedAnswers> answers)
    : answers_(std::move(answers)) {}

ScriptedSong::~ScriptedSong() { stopTimer(); }

juce::String ScriptedSong::planAnswer() {
    return "{\"plan\":" + planOf(kAllTracks) + R"(,"price":{"units":7,"estimatedUsd":0.02},"steps":)" +
           stepsJson(stepsOf(kAllTracks)) + R"(,"token":"tok"})";
}

juce::String ScriptedSong::cancelAnswer(const juce::String& buildId) {
    return buildId == "build-1" ? R"({"charged":3})" : R"({"charged":1})";
}

juce::String ScriptedSong::changeAnswer() const {
    const auto& change = answers_->songChange;
    if (change == "nothing")
        return R"({"changesNothing":true,"planCharged":0})";
    const bool free = isFreeChange(change);
    return juce::String(R"({"changeId":"change-1","changesNothing":false,"removed":["Keys"],"added":[],)") +
           (free ? R"("redone":{"notes":[],"sounds":[],"automation":false},)"
                   R"("kept":{"notes":["Kit","Bass","Lead"],"sounds":["Kit","Bass","Lead"],"automation":true},)"
                 : R"("redone":{"notes":["Kit","Bass","Lead"],"sounds":[],"automation":false},)"
                   R"("kept":{"notes":[],"sounds":["Kit","Bass","Lead"],"automation":true},)") +
           R"("sections":{"removed":[],"added":[],"changed":[]},"tempo":null,"key":null,"price":{"units":)" +
           (free ? "0" : "2") + R"(,"estimatedUsd":0.01},"planCharged":0,"plan":)" + planOf(kNoKeys) +
           ",\"steps\":" + stepsJson(stepsOf(kNoKeys)) + "}";
}

void ScriptedSong::build(AIProvider::RequestId id, AIProvider::StreamLineCallback onLine,
                         AIProvider::CompletionCallback finished) {
    open(first_, {id, std::move(onLine), std::move(finished), kAllTracks, stepsOf(kAllTracks), "build-1"});
}

// The sounds are taken from the first song; a free change takes the notes too.
void ScriptedSong::buildChange(AIProvider::RequestId id, AIProvider::StreamLineCallback onLine,
                               AIProvider::CompletionCallback finished) {
    const bool free = isFreeChange(answers_->songChange);
    open(change_, {id, std::move(onLine), std::move(finished), kNoKeys, stepsOf(kNoKeys), "build-2",
                   kNoKeys.size() * (free ? 2 : 1), !free});
}

// Nothing is sent before the caller has the request's id, as with a real connection: the first tick opens the stream.
void ScriptedSong::open(Slot& slot, Stream stream) {
    slot = std::make_shared<Stream>(std::move(stream));
    startTimer(kOpeningMs);
}

void ScriptedSong::sendOpening(const Slot& slot) {
    const auto stream = slot; // the slot empties when a line makes the app close the stream
    stream->next = 0;
    stream->onLine("{\"type\":\"steps\",\"buildId\":\"" + stream->buildId + "\",\"steps\":" + stepsJson(stream->steps) +
                   "}");
    for (; slot == stream && stream->next < stream->reused; ++stream->next)
        stream->onLine(stepLine(stream->steps[stream->next], "done", true));
}

// The first build's own steps rest while a change of it builds, as on the server.
void ScriptedSong::timerCallback() {
    auto& slot = change_ ? change_ : first_;
    if (!slot) {
        stopTimer();
        return;
    }
    const auto stream = slot;
    if (stream->next < 0)
        sendOpening(slot);
    if (slot != stream)
        return;
    startTimer(answers_->songStepMs);
    if (stream->running)
        stream->onLine(stepLine(stream->steps[stream->next++], "done"));
    stream->running = stream->next < stream->steps.size();
    if (stream->running) {
        stream->onLine(stepLine(stream->steps[stream->next], "running"));
        return;
    }
    const auto song = doneLine(stream->tracks, stream->darker);
    if (change_ && first_)
        finish(first_, R"({"type":"superseded"})");
    if (slot)
        finish(slot, song);
}

void ScriptedSong::finish(Slot& slot, const juce::String& lastLine) {
    const auto stream = std::exchange(slot, nullptr); // its answer may start the next request
    stream->onLine(lastLine);
    AIProvider::AIResponse response;
    response.success = true;
    stream->finished(response);
}

void ScriptedSong::cancel(AIProvider::RequestId id) {
    if (first_ && first_->id.value == id.value)
        first_.reset();
    if (change_ && change_->id.value == id.value)
        change_.reset();
}

} // namespace synth::testmode
