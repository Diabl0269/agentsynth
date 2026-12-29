// A Sequencer or Poly Sequencer pattern copied into a clip and back: the notes must be the ones the card plays, and
// what cannot come along must be counted.

#include "../../Modules/Sequencer/SequencerTestSupport.h"
#include "Modules/Envelope/EnvelopeTempoSync.h"
#include "Modules/PolySequencerModule.h"
#include "Modules/SequencerModule.h"
#include "Timeline/ClipNoteEvents.h"
#include "Timeline/PatternCopy/ClipPlacing.h"
#include "Timeline/PatternCopy/ClipToStepPattern.h"
#include "Timeline/PatternCopy/StepPatternToClip.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <cmath>
#include <tuple>

using namespace seqtest;

namespace {

constexpr double kRate = 48000.0;
constexpr double kBeat = 24000.0; // samples at 120 BPM

struct Note {
    double start = 0.0, end = 0.0;
    int pitch = 0, velocity = 0;
};

/** One pass of the card, as (start, end) in samples, sorted by start then pitch. */
std::vector<Note> playCard(synth::SequencerModuleBase& module, double beats) {
    module.prepareToPlay(kRate, 512);
    run(module, true);
    std::vector<Note> out;
    const int total = (int)std::lround(beats * kBeat);
    for (int position = 0; position < total;) {
        const int n = std::min(512, total - position);
        juce::AudioBuffer<float> buffer(8, n);
        buffer.clear();
        juce::MidiBuffer midi;
        module.processBlock(buffer, midi);
        for (const auto meta : midi) {
            const auto message = meta.getMessage();
            const double at = position + meta.samplePosition;
            if (message.isNoteOn())
                out.push_back({at, -1.0, message.getNoteNumber(), message.getVelocity()});
            else if (message.isNoteOff())
                for (auto& note : out)
                    if (note.pitch == message.getNoteNumber() && note.end < 0.0) {
                        note.end = at;
                        break;
                    }
        }
        position += n;
    }
    for (auto& note : out)
        if (note.end < 0.0)
            note.end = total;
    std::sort(out.begin(), out.end(),
              [](const Note& a, const Note& b) { return std::tie(a.start, a.pitch) < std::tie(b.start, b.pitch); });
    return out;
}

/** The clip after a trip through a document, as the timeline plays it. */
std::vector<Note> playClip(const synth::Clip& drawn, double beatsPerBar = 4.0) {
    synth::TimelineDoc doc;
    const auto track = doc.addTrack(synth::TrackKind::Midi, "Lead");
    const auto id = synth::addDrawnClip(doc, track, 0.0, drawn);
    EXPECT_TRUE(id.isValid());
    std::vector<Note> out;
    for (const auto& hit : synth::clipNoteEvents(*doc.getClip(id), beatsPerBar, 0, nullptr))
        out.push_back({hit.event.startBeat * kBeat, hit.event.endBeat * kBeat, hit.event.pitch, hit.event.velocity});
    std::sort(out.begin(), out.end(), [](const Note& a, const Note& b) {
        const auto sa = std::lround(a.start), sb = std::lround(b.start);
        return std::tie(sa, a.pitch) < std::tie(sb, b.pitch);
    });
    return out;
}

void expectSameNotes(const std::vector<Note>& clip, const std::vector<Note>& card, double endSlack = 260.0) {
    ASSERT_EQ(clip.size(), card.size());
    for (std::size_t i = 0; i < clip.size(); ++i) {
        EXPECT_NEAR(clip[i].start, card[i].start, 1.0) << "note " << i;
        EXPECT_NEAR(clip[i].end, card[i].end, endSlack) << "note " << i;
        EXPECT_EQ(clip[i].pitch, card[i].pitch) << "note " << i;
        EXPECT_EQ(clip[i].velocity, card[i].velocity) << "note " << i;
    }
}

synth::MusicalScale scaleOf(const synth::SequencerModuleBase& module) { return module.resolvedScale(std::nullopt); }

synth::DrawnClip copyOf(const synth::SequencerModuleBase& module) {
    return synth::clipFromStepPattern(module.getPattern(), module.readSettings(), scaleOf(module));
}

synth::StepPatternDraft backTo(const synth::SequencerModuleBase& module, const synth::Clip& clip, double bar = 4.0) {
    synth::StepPatternTarget target;
    target.poly = module.isPoly();
    target.rateIndex = synth::envelopeNoteDivisionIndex("1/4");
    target.current = module.getPattern();
    target.scale = scaleOf(module);
    return synth::stepPatternFromClip(clip, bar, target);
}

/** Eight steps with a rest, a roll, a nudge, loudness and short and long gates. */
synth::SequencerPattern variedPattern(synth::SequencerModuleBase& module) {
    auto pattern = patternOf(module, {60, 62, 64, 65, 67, 69, 71, 72});
    pattern.steps[2].on = false;
    pattern.steps[3].repeat = 3;
    pattern.steps[4].nudge = 0.25f;
    pattern.steps[5].velocity = 40;
    pattern.steps[6].gate = 0.9f;
    return pattern;
}

synth::MidiNote noteOf(double start, int pitch, double length = 0.25) {
    synth::MidiNote note;
    note.startBeat = start;
    note.pitch = pitch;
    note.lengthBeats = length;
    return note;
}

synth::Clip clipOf(double length, std::vector<synth::MidiNote> notes) {
    synth::Clip clip;
    clip.lengthBeats = length;
    clip.notes = std::move(notes);
    return clip;
}

} // namespace

TEST(StepPatternToClip, EveryRatePlaysWhatTheCardPlays) {
    for (const auto* rate : {"1/4", "1/8", "1/16", "1/8T", "1/8D", "1/2"}) {
        SCOPED_TRACE(rate);
        SequencerModule module;
        setChoice(module, "rate", rate);
        module.setPattern(variedPattern(module));
        const auto copy = copyOf(module);
        const double beats = 8.0 * module.readSettings().rateBeats;
        EXPECT_NEAR(copy.clip.lengthBeats, beats, 1.0e-9);
        expectSameNotes(playClip(copy.clip), playCard(module, beats));
        EXPECT_TRUE(synth::patternCopyText(copy.report).isEmpty());
    }
}

TEST(StepPatternToClip, AnotherTimeSignatureChangesNothing) {
    SequencerModule module;
    setChoice(module, "rate", "1/16");
    module.setPattern(variedPattern(module));
    expectSameNotes(playClip(copyOf(module).clip, 3.0), playCard(module, 2.0));
}

TEST(StepPatternToClip, TheWholePatternKnobsAreWrittenIntoTheNotes) {
    SequencerModule module;
    setChoice(module, "rate", "1/8");
    setNumber(module, "transpose", 5.0f);
    setNumber(module, "gate", 0.5f);
    setNumber(module, "velocity", 0.6f);
    module.setPattern(variedPattern(module));
    expectSameNotes(playClip(copyOf(module).clip), playCard(module, 4.0));

    setNumber(module, "chance", 0.5f);
    const auto copy = copyOf(module);
    ASSERT_FALSE(copy.clip.notes.empty());
    for (const auto& note : copy.clip.notes)
        EXPECT_EQ(note.chance, 50);
}

TEST(StepPatternToClip, ChanceAndConditionStayWithTheirNote) {
    SequencerModule module;
    setChoice(module, "rate", "1/16");
    auto pattern = module.getPattern();
    pattern.steps[1].chance = 30;
    pattern.steps[2].condHit = 2;
    pattern.steps[2].condOf = 4;
    module.setPattern(pattern);
    const auto clip = copyOf(module).clip;
    ASSERT_EQ(clip.notes.size(), 8u);
    EXPECT_EQ(clip.notes[1].chance, 30);
    EXPECT_EQ(clip.notes[2].condHit, 2);
    EXPECT_EQ(clip.notes[2].condOf, 4);
}

TEST(StepPatternToClip, ASlideBecomesOverlappingNotesAndTheToastSaysSo) {
    SequencerModule module;
    setChoice(module, "rate", "1/8");
    auto pattern = patternOf(module, {60, 64, 64, 67, 60, 60, 60, 60});
    pattern.steps[0].slide = true;
    pattern.steps[1].slide = true; // into the same note: an overlap would cut it short
    pattern.steps[7].slide = true; // into the end of the clip
    module.setPattern(pattern);
    const auto copy = copyOf(module);
    const auto& notes = copy.clip.notes;
    ASSERT_EQ(notes.size(), 8u);
    EXPECT_GT(notes[0].startBeat + notes[0].lengthBeats, notes[1].startBeat);
    EXPECT_LE(notes[1].startBeat + notes[1].lengthBeats, notes[2].startBeat + 1.0e-9);
    EXPECT_LE(notes[7].startBeat + notes[7].lengthBeats, copy.clip.lengthBeats + 1.0e-9);
    EXPECT_EQ(synth::patternCopyText(copy.report), "Slides are now overlapping notes.");
}

TEST(StepPatternToClip, ADrawnModLaneIsMentionedOnlyWhenThereIsOne) {
    SequencerModule module;
    auto pattern = module.getPattern();
    for (auto& step : pattern.steps)
        step.filter = 0.5f;
    module.setPattern(pattern);
    EXPECT_TRUE(synth::patternCopyText(copyOf(module).report).isEmpty());
    pattern.steps[3].filter = 0.9f;
    module.setPattern(pattern);
    EXPECT_EQ(synth::patternCopyText(copyOf(module).report), "The Mod lane stays on the card.");
}

TEST(StepPatternToClip, ChordsAreTheirNotesAndARandomOneIsTheFirstItPlays) {
    PolySequencerModule module;
    setChoice(module, "rate", "1/8");
    auto pattern = module.getPattern();
    const synth::SequencerChord chords[] = {synth::SequencerChord::Major, synth::SequencerChord::Add9,
                                            synth::SequencerChord::Unison, synth::SequencerChord::Min7};
    for (int i = 0; i < 8; ++i) {
        pattern.steps[(std::size_t)i] = {};
        pattern.steps[(std::size_t)i].pitch = (std::uint8_t)(50 + i);
        pattern.steps[(std::size_t)i].chord = chords[i % 4];
    }
    module.setPattern(pattern);
    expectSameNotes(playClip(copyOf(module).clip), playCard(module, 4.0));
    EXPECT_TRUE(synth::patternCopyText(copyOf(module).report).isEmpty());

    pattern.steps[5].chord = synth::SequencerChord::Random;
    module.setPattern(pattern);
    const auto copy = copyOf(module);
    expectSameNotes(playClip(copy.clip), playCard(module, 4.0));
    EXPECT_EQ(synth::patternCopyText(copy.report), "Random chords stay as they play the first time.");
}

TEST(ClipToStepPattern, ThereAndBackSoundsTheSame) {
    for (const auto* rate : {"1/4", "1/8", "1/16", "1/16T", "1/8D"}) {
        SCOPED_TRACE(rate);
        SequencerModule module;
        setChoice(module, "rate", rate);
        auto pattern = variedPattern(module);
        pattern.steps[3].repeat = 1;
        module.setPattern(pattern);
        const auto clip = copyOf(module).clip;
        const auto draft = backTo(module, clip);
        EXPECT_EQ(draft.report.copied(), draft.report.notes);

        SequencerModule other;
        other.setPattern(draft.pattern);
        setNumber(other, "steps", (float)draft.steps);
        setChoice(other, "rate", synth::envelopeNoteDivisions()[draft.rateIndex]);
        const double beats = clip.lengthBeats;
        EXPECT_NEAR(draft.steps * other.readSettings().rateBeats, beats, 1.0e-3);
        expectSameNotes(playCard(other, beats), playCard(module, beats));
    }
}

TEST(ClipToStepPattern, ARollComesBackAsRepeat) {
    SequencerModule module;
    setChoice(module, "rate", "1/16");
    module.setPattern(variedPattern(module));
    const auto draft = backTo(module, copyOf(module).clip);
    EXPECT_EQ(synth::envelopeNoteDivisions()[draft.rateIndex], "1/16");
    EXPECT_EQ(draft.steps, 8);
    EXPECT_EQ(draft.pattern.steps[3].repeat, 3);
    EXPECT_FLOAT_EQ(draft.pattern.steps[4].nudge, 0.25f);
}

TEST(ClipToStepPattern, EmptyStepsAreSilentAllTheWay) {
    SequencerModule module;
    const auto draft = backTo(module, clipOf(4.0, {noteOf(1.0, 48)}));
    int on = 0;
    for (const auto& step : draft.pattern.steps)
        on += step.on ? 1 : 0;
    EXPECT_EQ(on, 1);
}

TEST(ClipToStepPattern, OverlappingNotesBecomeASlide) {
    SequencerModule module;
    const auto draft =
        backTo(module, clipOf(1.0, {noteOf(0.0, 48, 0.28), noteOf(0.25, 55), noteOf(0.5, 48), noteOf(0.75, 50)}));
    EXPECT_TRUE(draft.pattern.steps[0].slide);
    EXPECT_FALSE(draft.pattern.steps[1].slide);
    EXPECT_TRUE(synth::patternCopyText(draft.report).isEmpty()) << synth::patternCopyText(draft.report);
}

TEST(ClipToStepPattern, AMonoCardKeepsTheLowestNoteOfAChord) {
    SequencerModule module;
    const auto draft =
        backTo(module, clipOf(1.0, {noteOf(0.0, 48), noteOf(0.0, 52), noteOf(0.0, 55), noteOf(0.5, 50)}));
    EXPECT_EQ(draft.pattern.steps[0].pitch, 48);
    EXPECT_EQ(draft.report.chordNotes, 2);
    EXPECT_EQ(synth::patternCopyText(draft.report), "Copied 2 of 4 notes. 2 notes belonged to chords it cannot play.");
}

TEST(ClipToStepPattern, APolyCardKeepsChordsItCanName) {
    PolySequencerModule module;
    const auto draft = backTo(module, clipOf(1.0, {noteOf(0.0, 48), noteOf(0.0, 51), noteOf(0.0, 55), noteOf(0.0, 58),
                                                   noteOf(0.5, 48), noteOf(0.5, 49), noteOf(0.5, 50)}));
    EXPECT_EQ(draft.pattern.steps[0].chord, synth::SequencerChord::Min7);
    EXPECT_EQ(draft.report.chordNotes, 2) << "no chord is called C, C sharp, D";
    int second = 0;
    for (int i = 1; i < draft.steps; ++i)
        if (draft.pattern.steps[(std::size_t)i].on)
            second = i;
    EXPECT_EQ(draft.pattern.steps[(std::size_t)second].pitch, 48);
    EXPECT_EQ(draft.pattern.steps[(std::size_t)second].chord, synth::SequencerChord::Unison);
}

TEST(ClipToStepPattern, LongNotesAndNotesPastTheEndAreReported) {
    SequencerModule module;
    std::vector<synth::MidiNote> notes{noteOf(0.0, 48, 3.0)};
    for (int i = 0; i < 4; ++i)
        notes.push_back(noteOf(4.0 + i * 0.25, 50));
    const auto cut = backTo(module, clipOf(8.0, notes));
    EXPECT_TRUE(cut.report.longNotesCut);
    EXPECT_EQ(synth::patternCopyText(cut.report), "Long notes end after one step.");

    notes.clear();
    for (int i = 0; i < 160; ++i)
        notes.push_back(noteOf(i * 0.25, 40 + i % 12));
    const auto past = backTo(module, clipOf(40.0, notes));
    EXPECT_EQ(past.steps, 128);
    EXPECT_EQ(past.report.pastEnd, 32);
}

TEST(ClipToStepPattern, TripletsGetATripletRate) {
    SequencerModule module;
    std::vector<synth::MidiNote> notes;
    for (int i = 0; i < 12; ++i)
        notes.push_back(noteOf(i / 3.0, 48, 0.3));
    const auto draft = backTo(module, clipOf(4.0, notes));
    EXPECT_EQ(synth::envelopeNoteDivisions()[draft.rateIndex], "1/8T");
    EXPECT_EQ(draft.steps, 12);
}

TEST(ClipToStepPattern, SwingAndLateNotesBecomeNudge) {
    SequencerModule module;
    auto clip = clipOf(1.0, {noteOf(0.0, 48), noteOf(0.25, 50), noteOf(0.5, 52), noteOf(0.75, 53)});
    clip.swing = 0.6;
    clip.swingStep = {16, {}};
    const auto draft = backTo(module, clip);
    EXPECT_EQ(synth::envelopeNoteDivisions()[draft.rateIndex], "1/16");
    EXPECT_NEAR(draft.pattern.steps[1].nudge, 0.2, 1.0e-5);
    EXPECT_FALSE(draft.pattern.steps[1].slide) << "swing alone makes no slide";
    EXPECT_FLOAT_EQ(draft.pattern.steps[2].nudge, 0.0f);
}

TEST(ClipToStepPattern, NotesTheCardsScaleMovesAreCounted) {
    SequencerModule module;
    setChoice(module, "scale", "Major");
    setNumber(module, "followSongKey", 0.0f);
    const auto draft = backTo(module, clipOf(1.0, {noteOf(0.0, 60), noteOf(0.5, 61)}));
    EXPECT_EQ(draft.report.outOfScale, 1);
    EXPECT_EQ(synth::patternCopyText(draft.report), "1 note moved into the card's scale.");
}

TEST(ClipToStepPattern, TheModLaneAndSeedOfTheCardStay) {
    SequencerModule module;
    auto pattern = module.getPattern();
    pattern.seed = 77;
    pattern.steps[9].filter = 0.8f;
    module.setPattern(pattern);
    const auto draft = backTo(module, clipOf(4.0, {noteOf(0.0, 60)}));
    EXPECT_EQ(draft.pattern.seed, 77u);
    EXPECT_FLOAT_EQ(draft.pattern.steps[9].filter, 0.8f);
}
