// A drum clip's grid as a note length (triplet and dotted included): the step's length, the file key, clips saved
// before it existed, the fields that carry it, and how TimelineSnapshot reads swing and a drum's own length on it.

#include "Modules/Envelope/NoteLength.h"
#include "Timeline/TimelineSnapshot.h"
#include "TimelineDocTestHelpers.h"

using synth::DrumStep;
using synth::NoteKind;

namespace {

constexpr DrumStep kTriplet16{NoteKind::triplet, 16};
constexpr DrumStep kDotted8{NoteKind::dotted, 8};

synth::MidiNote hit(double beat, int pitch) {
    synth::MidiNote n;
    n.startBeat = beat;
    n.pitch = pitch;
    n.lengthBeats = 0.1;
    return n;
}

struct StepFixture {
    TimelineDoc doc;
    synth::TrackId track = doc.addTrack(TrackKind::Midi, "Drums");
    ClipId clip = doc.addClip(track, 0.0, 4.0, "Beat");

    const synth::Clip& c() { return *doc.getClip(clip); }
    std::vector<double> starts(double beatsPerBar = 4.0) {
        const auto snapshot = synth::TimelineSnapshot::buildFrom(doc, beatsPerBar);
        EXPECT_TRUE(snapshot->selfCheck());
        std::vector<double> out;
        for (const auto& e : snapshot->notes)
            out.push_back(e.startBeat);
        return out;
    }
};

juce::String fileWith(TimelineDoc& doc, const juce::String& stepText) {
    return juce::JSON::toString(doc.toVar()).replace("\"1/16T\"", stepText);
}

} // namespace

TEST(ClipDrumStepTest, EveryChoiceHasItsLengthAndReadsItsOwnNameBack) {
    EXPECT_NEAR(kTriplet16.beats(), 1.0 / 6.0, 1e-12) << "six to a beat";
    EXPECT_DOUBLE_EQ(kDotted8.beats(), 0.75);
    EXPECT_DOUBLE_EQ((DrumStep{NoteKind::straight, 32}.beats()), 0.125);
    for (const auto kind : {NoteKind::straight, NoteKind::triplet, NoteKind::dotted})
        for (const int denominator : {8, 16, 32, 64}) {
            const DrumStep step{kind, denominator};
            DrumStep read;
            ASSERT_TRUE(DrumStep::fromName(step.name(), read)) << step.name();
            EXPECT_TRUE(read == step) << step.name();
        }
}

TEST(ClipDrumStepTest, NamesThatAreNoGridStepAreRefused) {
    for (const char* name : {"", "Bar", "Off", "1/4", "1/12", "3/8", "1/016", " 1/16", "1/16X", "1/128T", "0/16"}) {
        DrumStep step = kDotted8;
        EXPECT_FALSE(DrumStep::fromName(name, step)) << name;
        EXPECT_TRUE(step == kDotted8) << name << " left the output alone";
    }
}

TEST(ClipDrumStepTest, AnOldClipKeepsItsBarDividedGridInEveryMeterAndWritesNoKey) {
    StepFixture f;
    ASSERT_TRUE(f.doc.setClipStepsPerBar(f.clip, 32));
    const auto text = juce::JSON::toString(f.doc.toVar());
    EXPECT_FALSE(text.contains("drumStep"));
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(f.doc.toVar()));
    const auto* c = loaded.getClip(f.clip);
    ASSERT_NE(c, nullptr);
    EXPECT_FALSE(c->drumStep.isSet());
    EXPECT_DOUBLE_EQ(c->stepBeats(4.0), 0.125);
    EXPECT_DOUBLE_EQ(c->stepBeats(3.0), 0.09375);
    EXPECT_EQ(juce::JSON::toString(loaded.toVar()), text) << "loading and saving changes nothing";
}

TEST(ClipDrumStepTest, ANoteLengthStepIsTheSameLengthInEveryMeter) {
    StepFixture f;
    ASSERT_TRUE(f.doc.setClipDrumStep(f.clip, kDotted8));
    EXPECT_DOUBLE_EQ(f.c().stepBeats(4.0), 0.75);
    EXPECT_DOUBLE_EQ(f.c().stepBeats(3.0), 0.75);
}

TEST(ClipDrumStepTest, ItRoundTripsAsItsNameAndABadOneIsRefused) {
    StepFixture f;
    ASSERT_TRUE(f.doc.setClipDrumStep(f.clip, kTriplet16));
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(f.doc.toVar()));
    EXPECT_TRUE(loaded.getClip(f.clip)->drumStep == kTriplet16);
    ASSERT_TRUE(fileWith(f.doc, "\"1/16T\"").contains("1/16T"));
    for (const char* bad : {"\"1/4\"", "\"1/12\"", "\"\"", "16", "true", "[]"}) {
        juce::var parsed;
        ASSERT_TRUE(juce::JSON::parse(fileWith(f.doc, bad), parsed).wasOk());
        TimelineDoc rejected;
        EXPECT_FALSE(rejected.fromVar(parsed)) << bad;
    }
}

TEST(ClipDrumStepTest, TheTwoGridsReplaceEachOtherAndBadStepsAreRefused) {
    StepFixture f;
    ASSERT_TRUE(f.doc.setClipStepsPerBar(f.clip, 32));
    ASSERT_TRUE(f.doc.setClipDrumStep(f.clip, kTriplet16));
    EXPECT_EQ(f.c().stepsPerBar, synth::Clip::kDefaultStepsPerBar);
    EXPECT_FALSE(f.doc.setClipDrumStep(f.clip, {NoteKind::straight, 12}));
    EXPECT_TRUE(f.c().drumStep == kTriplet16);
    ASSERT_TRUE(f.doc.setClipStepsPerBar(f.clip, 16));
    EXPECT_FALSE(f.c().drumStep.isSet()) << "a bar-divided pick drops the note length";
}

TEST(ClipDrumStepTest, LinkedClipsShareItAndDuplicateAndSplitCarryIt) {
    StepFixture f;
    f.doc.addNote(f.clip, hit(0.0, 36));
    const auto twin = f.doc.duplicateClipLinked(f.clip);
    ASSERT_TRUE(twin.isValid());
    ASSERT_TRUE(f.doc.setClipDrumStep(f.clip, kTriplet16));
    EXPECT_TRUE(f.doc.getClip(twin)->drumStep == kTriplet16);
    const auto copy = f.doc.duplicateClip(f.clip);
    ASSERT_TRUE(copy.isValid());
    EXPECT_TRUE(f.doc.getClip(copy)->drumStep == kTriplet16);
    const auto halves = f.doc.splitClip(copy, 2.0);
    ASSERT_TRUE(halves.second.isValid());
    EXPECT_TRUE(f.doc.getClip(halves.second)->drumStep == kTriplet16);
}

TEST(ClipDrumStepTest, SwingPushesEveryOddTripletAndDottedStep) {
    StepFixture f;
    ASSERT_TRUE(f.doc.setClipDrumStep(f.clip, kTriplet16));
    for (int step = 0; step < 3; ++step)
        f.doc.addNote(f.clip, hit(kTriplet16.beats() * step, 42));
    ASSERT_TRUE(f.doc.setClipSwing(f.clip, 0.6));
    auto starts = f.starts();
    ASSERT_EQ(starts.size(), 3u);
    EXPECT_NEAR(starts[0], 0.0, 1e-9);
    EXPECT_NEAR(starts[1], (1.0 + 0.2) / 6.0, 1e-9) << "a fifth of a step late";
    EXPECT_NEAR(starts[2], 2.0 / 6.0, 1e-9);

    StepFixture d;
    ASSERT_TRUE(d.doc.setClipDrumStep(d.clip, kDotted8));
    d.doc.addNote(d.clip, hit(0.75, 42));
    d.doc.addNote(d.clip, hit(1.5, 42));
    ASSERT_TRUE(d.doc.setClipSwing(d.clip, 0.6));
    starts = d.starts();
    ASSERT_EQ(starts.size(), 2u);
    EXPECT_NEAR(starts[0], 0.75 * 1.2, 1e-9);
    EXPECT_NEAR(starts[1], 1.5, 1e-9);
}

TEST(ClipDrumStepTest, ADrumsOwnLengthCountsTripletAndDottedSteps) {
    StepFixture f;
    ASSERT_TRUE(f.doc.setClipDrumStep(f.clip, kTriplet16));
    f.doc.addNote(f.clip, hit(0.0, 42));
    ASSERT_TRUE(f.doc.setClipRowLength(f.clip, 42, 9)); // nine steps are one and a half beats
    auto starts = f.starts();
    ASSERT_EQ(starts.size(), 3u);
    EXPECT_NEAR(starts[1], 1.5, 1e-9);
    EXPECT_NEAR(starts[2], 3.0, 1e-9);

    ASSERT_TRUE(f.doc.setClipDrumStep(f.clip, kDotted8));
    ASSERT_TRUE(f.doc.setClipRowLength(f.clip, 42, 2)); // two steps are one and a half beats too
    starts = f.starts();
    ASSERT_EQ(starts.size(), 3u);
    EXPECT_NEAR(starts[1], 1.5, 1e-9);
}
