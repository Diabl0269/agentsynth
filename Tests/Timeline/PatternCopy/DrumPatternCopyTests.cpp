// A Drum Sequencer pattern copied into a clip and back: both must play the same hits, and what cannot come along must
// be counted.

#include "../../Modules/DrumSequencer/DrumSequencerTestSupport.h"
#include "Modules/Envelope/NoteLength.h"
#include "Modules/TimelineMidiSourceModule.h"
#include "Timeline/PatternCopy/ClipPlacing.h"
#include "Timeline/PatternCopy/DrumPatternCopy.h"
#include "Timeline/TimelineSnapshot.h"
#include <algorithm>
#include <set>
#include <sstream>
#include <string>

using namespace drumseqtest;

namespace {

constexpr const char* kUuid = "11111111-2222-3333-4444-555555555555";

/** The card's own knobs over `pattern`, for `bars` bars locked to a transport that does not loop. */
Hits playCard(const synth::DrumSequencerPattern& pattern, const synth::DrumBeatKnobs& knobs, int bars = 1) {
    Rig rig;
    EXPECT_TRUE(rig.seq.setPatternClip(0, pattern.clip));
    for (const auto& [pitch, amounts] : pattern.drums)
        rig.seq.setDrumAmounts(0, pitch, amounts);
    rig.set(ids::kDensity, (float)knobs.density);
    rig.set(ids::kChance, (float)knobs.chance);
    rig.set(ids::kVariation, (float)knobs.variation);
    rig.set(ids::kSwing, (float)knobs.swing);
    rig.follow();
    rig.transport.play();
    rig.renderTo((juce::int64)bars * kBar);
    return sorted(rig.hits);
}

/** The clip in a song in `beatsPerBar`, put there the way the app does and played by the real Track In. */
Hits playInSong(const synth::Clip& clip, double beatsPerBar = 4.0) {
    synth::TimelineDoc doc;
    const auto track = doc.addTrack(synth::TrackKind::Midi, "Drums");
    doc.setTrackBinding(track, kUuid);
    EXPECT_TRUE(synth::addDrawnClip(doc, track, 0.0, clip).isValid());
    const auto snapshot = synth::TimelineSnapshot::buildFrom(doc, beatsPerBar);
    synth::TransportService transport;
    transport.prepare(kRate, 512);
    TimelineMidiSourceModule trackIn;
    trackIn.setPlayHead(&transport);
    trackIn.prepareToPlay(kRate, 512);
    trackIn.setNodeUuid(kUuid);
    transport.play();
    Hits hits;
    const auto end = (juce::int64)(clip.lengthBeats * kBeat);
    for (juce::int64 position = 0; position < end;) {
        const int n = (int)std::min<juce::int64>(512, end - position);
        transport.tick(n);
        transport.setCurrentTimelineSnapshot(snapshot.get());
        juce::AudioBuffer<float> buffer(1, n);
        buffer.clear();
        juce::MidiBuffer midi;
        trackIn.processBlock(buffer, midi);
        for (const auto meta : midi) {
            const auto message = meta.getMessage();
            hits.push_back({position + meta.samplePosition, message.getNoteNumber(),
                            message.isNoteOn() ? (int)message.getVelocity() : 0});
        }
        position += n;
    }
    return sorted(hits);
}

/** Hats on every sixteenth and a kick, with a nudge, a roll, a flam, a swung drum and a shorter one. */
synth::DrumSequencerPattern busyPattern() {
    PatternDoc p;
    for (int i = 0; i < 16; ++i)
        p.add(i * 0.25, kHat, 70 + i);
    p.add(0.0, kKick, 120);
    p.add(2.5, kKick, 100);
    EXPECT_TRUE(p.doc.setNoteNudge(p.add(1.0, kSnare), -0.3));
    EXPECT_TRUE(p.doc.setNoteRepeat(p.add(3.0, kSnare), 3, false));
    EXPECT_TRUE(p.doc.setNoteRepeat(p.add(3.5, kSnare), 1, true));
    p.add(0.25, 45);
    EXPECT_TRUE(p.doc.setClipRowLength(p.clip, 45, 6));
    EXPECT_TRUE(p.doc.setClipRowSwing(p.clip, 45, 0.6));
    synth::DrumSequencerPattern pattern;
    pattern.clip = p.get();
    pattern.drums[kHat] = {0.4f, 1.0f};
    return pattern;
}

/** The first place two renders differ, which a long list of hits printed whole cuts off. */
std::string firstDifference(const Hits& song, const Hits& card) {
    const auto [a, b] = std::mismatch(song.begin(), song.end(), card.begin(), card.end());
    std::ostringstream text;
    text << "song " << song.size() << " events, card " << card.size() << "; first difference: song ";
    a != song.end() ? text << *a : text << "ends";
    text << ", card ";
    b != card.end() ? text << *b : text << "ends";
    return text.str();
}

const synth::MidiNote* noteAt(const synth::Clip& clip, double beat, int pitch) {
    for (const auto& note : clip.notes)
        if (note.pitch == pitch && std::abs(note.startBeat - beat) < 1.0e-6)
            return &note;
    return nullptr;
}

} // namespace

TEST(DrumPatternToClip, TheClipPlaysWhatTheCardPlayed) {
    const auto pattern = busyPattern();
    // Floats, as the card keeps them: a hit can come in at exactly 70%, and 0.7f lies just below it.
    for (const synth::DrumBeatKnobs knobs : {synth::DrumBeatKnobs{}, synth::DrumBeatKnobs{0.7f, 1.0, 0.0, 0.0},
                                             synth::DrumBeatKnobs{0.35f, 1.0, 0.0, 0.6f}}) {
        const auto copy = synth::clipFromDrumPattern(pattern, knobs);
        const auto card = playCard(pattern, knobs);
        ASSERT_FALSE(card.empty());
        const auto song = playInSong(copy.clip);
        EXPECT_EQ(song, card) << firstDifference(song, card) << ", density " << knobs.density << ", swing "
                              << knobs.swing;
        EXPECT_EQ(copy.report.copied(), copy.report.notes);
        EXPECT_TRUE(synth::patternCopyText(copy.report).isEmpty()) << synth::patternCopyText(copy.report);
    }
}

TEST(DrumPatternToClip, TheKnobsGoIntoTheClipsOwnAmounts) {
    synth::DrumSequencerPattern pattern;
    pattern.clip = basicBeat();
    pattern.drums[kHat] = {0.4f, 0.5f};
    const auto clip = synth::clipFromDrumPattern(pattern, {0.7, 0.8, 0.3, 0.0}).clip;
    EXPECT_DOUBLE_EQ(clip.variation, 0.3);
    ASSERT_EQ(clip.drumRows.size(), 3u);
    for (const auto& row : clip.drumRows) {
        EXPECT_NEAR(row.density, row.pitch == kHat ? 0.6 : 0.7, 1.0e-6) << row.pitch;
        EXPECT_NEAR(row.chance, row.pitch == kHat ? 0.4 : 0.8, 1.0e-6) << row.pitch;
    }
}

TEST(DrumPatternToClip, AnotherTimeSignatureChangesNothing) {
    auto pattern = busyPattern();
    pattern.drums.clear(); // which hits Density drops depends on the bar
    const auto clip = synth::clipFromDrumPattern(pattern, {}).clip;
    EXPECT_EQ(playInSong(clip, 3.0), playInSong(clip, 4.0));
    EXPECT_EQ(playInSong(clip, 3.0), playCard(pattern, {}));
}

TEST(DrumPatternToClip, TripletAndDottedGridsKeepTheirSteps) {
    for (const auto kind : {synth::NoteKind::triplet, synth::NoteKind::dotted}) {
        PatternDoc p(3.0);
        ASSERT_TRUE(p.doc.setClipDrumStep(p.clip, {kind, 16}));
        const double step = p.get().stepBeats(4.0);
        for (int i = 0; i < 6; ++i)
            p.add(i * step, kHat);
        ASSERT_TRUE(p.doc.setClipSwing(p.clip, 0.6));
        synth::DrumSequencerPattern pattern;
        pattern.clip = p.get();
        const auto copy = synth::clipFromDrumPattern(pattern, {});
        EXPECT_EQ(copy.clip.drumStep, (synth::DrumStep{kind, 16}));
        EXPECT_DOUBLE_EQ(copy.clip.lengthBeats, 3.0);
        EXPECT_EQ(onsOf(playInSong(copy.clip)).size(), 6u);
    }
}

TEST(ClipToDrumPattern, ThereAndBackSoundsTheSame) {
    const auto pattern = busyPattern();
    for (const synth::DrumBeatKnobs knobs : {synth::DrumBeatKnobs{}, synth::DrumBeatKnobs{0.6, 0.9, 0.0, 0.4}}) {
        const auto clip = synth::clipFromDrumPattern(pattern, knobs).clip;
        const auto back = synth::drumPatternFromClip(clip, 4.0, knobs);
        EXPECT_EQ(back.report.copied(), back.report.notes);
        EXPECT_TRUE(synth::patternCopyText(back.report).isEmpty()) << synth::patternCopyText(back.report);
        for (const int pitch : {kKick, kSnare, kHat}) {
            EXPECT_NEAR(back.pattern.amountsFor(pitch).density, pattern.amountsFor(pitch).density, 1.0e-6);
            EXPECT_NEAR(back.pattern.amountsFor(pitch).chance, pattern.amountsFor(pitch).chance, 1.0e-6);
        }
        auto calm = knobs;
        calm.chance = 1.0; // rolls come from note ids, which a copy renews
        EXPECT_EQ(onsOf(playCard(back.pattern, calm)), onsOf(playCard(pattern, calm)));
    }
}

TEST(ClipToDrumPattern, OffGridTimingBecomesNudge) {
    PatternDoc p;
    p.add(0.0, kKick);
    p.add(1.07, kSnare); // played late, on no finer grid
    const auto before = onsOf(playInSong(p.get()));
    const auto draft = synth::drumPatternFromClip(p.get(), 4.0, {});
    const auto* late = noteAt(draft.pattern.clip, 1.0, kSnare);
    ASSERT_NE(late, nullptr);
    EXPECT_NEAR(late->nudge, 0.07 / 0.25, 1.0e-6);
    EXPECT_EQ(onsOf(playCard(draft.pattern, {})), before);
    EXPECT_EQ(draft.report.copied(), 2);
}

TEST(ClipToDrumPattern, AFinerGridIsPickedBeforeHitsAreMerged) {
    PatternDoc p;
    for (int i = 0; i < 8; ++i)
        p.add(i * 0.125, kHat); // thirty-seconds under a sixteenth view
    const auto draft = synth::drumPatternFromClip(p.get(), 4.0, {});
    EXPECT_EQ(draft.report.sharedStep, 0);
    EXPECT_EQ(draft.pattern.clip.notes.size(), 8u);
    EXPECT_EQ(draft.pattern.clip.drumStep, (synth::DrumStep{synth::NoteKind::straight, 32}));
}

TEST(ClipToDrumPattern, ASecondHitInAStepJoinsItAndIsCounted) {
    PatternDoc p;
    for (int i = 0; i < 12; ++i)
        p.add(i * 0.25, kHat);
    p.add(3.00, kSnare, 80);
    p.add(3.07, kSnare, 110);
    p.add(3.50, kSnare, 80);
    p.add(3.57, kSnare, 60);
    const auto draft = synth::drumPatternFromClip(p.get(), 4.0, {});
    EXPECT_EQ(draft.report.sharedStep, 2);
    EXPECT_EQ(synth::patternCopyText(draft.report), "Copied 14 of 16 notes. 2 notes shared a step.");
    ASSERT_NE(noteAt(draft.pattern.clip, 3.0, kSnare), nullptr);
    EXPECT_EQ(noteAt(draft.pattern.clip, 3.0, kSnare)->velocity, 110);
}

TEST(ClipToDrumPattern, HitsPastTheLongestPatternAreCounted) {
    PatternDoc p(80.0);
    p.add(0.0, kKick);
    p.add(63.75, kKick);
    p.add(64.0, kKick);
    p.add(79.0, kKick);
    const auto draft = synth::drumPatternFromClip(p.get(), 4.0, {});
    EXPECT_EQ(draft.report.pastEnd, 2);
    EXPECT_DOUBLE_EQ(draft.pattern.clip.lengthBeats, 64.0);
    EXPECT_TRUE(synth::patternCopyText(draft.report).contains("2 notes were past its last step."));
}

TEST(ClipToDrumPattern, AClipInThreeFourKeepsItsTimes) {
    PatternDoc p(3.0);
    ASSERT_TRUE(p.doc.setNoteNudge(p.add(0.1875 * 2, kSnare), 0.25)); // the third of sixteen cells of a 3/4 bar
    ASSERT_TRUE(p.doc.setClipRowLength(p.clip, kSnare, 8));
    const auto draft = synth::drumPatternFromClip(p.get(), 3.0, {});
    EXPECT_EQ(draft.pattern.clip.drumStep, (synth::DrumStep{synth::NoteKind::dotted, 32}));
    const auto song = onsOf(playInSong(p.get(), 3.0));
    Rig rig;
    ASSERT_TRUE(rig.seq.setPatternClip(0, draft.pattern.clip));
    rig.renderTo(3 * kBeat);
    EXPECT_EQ(onsOf(rig.hits), song);
}

TEST(ClipToDrumPattern, MutedNotesStaySilentAndAreNotCounted) {
    PatternDoc p;
    p.add(0.0, kKick);
    ASSERT_TRUE(p.doc.setNoteMuted(p.add(1.0, kKick), true));
    const auto draft = synth::drumPatternFromClip(p.get(), 4.0, {});
    EXPECT_EQ(draft.report.notes, 1);
    EXPECT_EQ(onsOf(playCard(draft.pattern, {})).size(), 1u);
}

TEST(ClipPlacing, GoesAfterEveryClipInTheWay) {
    synth::TimelineDoc doc;
    const auto track = doc.addTrack(synth::TrackKind::Midi, "Drums");
    doc.addClip(track, 0.0, 4.0, "A");
    doc.addClip(track, 6.0, 4.0, "B");
    const auto& clips = doc.getTrack(track)->clips;
    EXPECT_DOUBLE_EQ(synth::freeStartAfter(clips, 4.0, 2.0), 4.0) << "a gap of just the right length";
    EXPECT_DOUBLE_EQ(synth::freeStartAfter(clips, 1.0, 2.0), 4.0);
    EXPECT_DOUBLE_EQ(synth::freeStartAfter(clips, 1.0, 4.0), 10.0) << "the gap is too short";
    EXPECT_DOUBLE_EQ(synth::freeStartAfter(clips, 12.0, 4.0), 12.0);
}
