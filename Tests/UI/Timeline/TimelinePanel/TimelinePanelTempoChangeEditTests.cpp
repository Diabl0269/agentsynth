// TimelinePanelTempoChangeEditTests.cpp -- cutting, pasting and moving audio in a song whose tempo changes: each edit
// is made through the timeline panel, rendered, and compared sample for sample with the audio that was under it.

#include "../../../Timeline/AudioClipPlaybackRig.h"
#include "AppUndoManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineSectionStrip/TimelineSectionStrip.h"
#include <gtest/gtest.h>

using namespace audio_clip_rig;
using RangeChoice = synth::ui::TimelineClipLaneArea::RangeChoice;

namespace {

// 120 bpm for beat 0, then 60 bpm: one beat a bar, so the change can fall on beat 1.
double songSeconds(double beat) { return beat <= 1.0 ? 0.5 * beat : beat - 0.5; }

/** Audio expected from `from` to `to` (beats), reading the file from `sourceSeconds`. What lies outside the pieces is
 * not checked. */
struct Heard {
    double from, to, sourceSeconds;
};

// The one audio clip, from clipStart to clipEnd, reading its file from 0, under the tempo change.
struct TempoSong {
    Fixture f;
    AppUndoManager undo;
    std::unique_ptr<synth::ui::TimelinePanelComponent> panel;
    double (*seconds)(double) = songSeconds; // where each beat falls, for a test that changes the tempo again

    TempoSong(double clipStart, double clipEnd) {
        EXPECT_TRUE(f.build(clipStart, clipEnd - clipStart, 9 * (juce::int64)kSampleRate));
        auto& transport = f.driver->getTransport();
        EXPECT_TRUE(transport.setTimeSignature(1, 4));
        synth::TempoChangeList changes;
        changes.items[0].bar = 1;
        changes.items[0].bpm = 60.0;
        changes.count = 1;
        EXPECT_TRUE(transport.setTempoChanges(changes));
        panel = std::make_unique<synth::ui::TimelinePanelComponent>();
        panel->setTimelineDoc(&f.doc);
        panel->setUndoManager(&undo);
        panel->setTransport(&transport);
        panel->setSize(1200, 360);
        panel->getViewState().snap = synth::ui::TimelineViewState::Snap::Off;
    }
    ~TempoSong() { panel.reset(); }

    void range(double from, double to, RangeChoice choice) {
        auto& lane = panel->getClipLaneArea();
        lane.setRange(f.trackId, from, f.trackId, to);
        ASSERT_TRUE(lane.applyRangeChoice(choice));
    }

    // Sections over the given [from, to) spans, made where no clip is yet.
    std::vector<synth::PlacementId> emptySections(const std::vector<std::pair<double, double>>& spans) {
        const auto removed = *f.doc.getClip(f.clipId);
        f.doc.removeClip(f.clipId);
        std::vector<synth::PlacementId> ids;
        for (const auto& [from, to] : spans) {
            EXPECT_TRUE(
                f.doc.makeSection(from, to, "Verse" + juce::String((int)ids.size()), 0xff808080, 0.5).isValid());
            ids.push_back(f.doc.getPlacements().back().id);
        }
        f.clipId = f.doc.addClip(f.trackId, removed.startBeat, removed.lengthBeats, "Clip");
        EXPECT_TRUE(f.doc.setClipAsset(f.clipId, kAssetRef, 0.0));
        return ids;
    }

    synth::PlacementId emptySection(double from, double to) { return emptySections({{from, to}}).front(); }

    // Back to 120 bpm at beat 5, so the two sides of an edit play at different tempos.
    void changeBackAtBeatFive() {
        synth::TempoChangeList changes;
        changes.items[0].bar = 1;
        changes.items[0].bpm = 60.0;
        changes.items[1].bar = 5;
        changes.items[1].bpm = 120.0;
        changes.count = 2;
        EXPECT_TRUE(f.driver->getTransport().setTempoChanges(changes));
        seconds = [](double beat) { return beat <= 5.0 ? songSeconds(beat) : songSeconds(5.0) + 0.5 * (beat - 5.0); };
    }

    // Seconds of the file the clip, starting at beat 1, plays at `beat` before any edit.
    double fileAt(double beat) const { return seconds(beat) - seconds(1.0); }

    synth::SongTempo tempo() { return {0.5, &f.driver->getTransport().getTempoMap()}; }

    // A section over [from, to) of the clip, cut out of it the way the panel makes one.
    synth::PlacementId section(double from, double to) {
        EXPECT_TRUE(f.doc.makeSection(from, to, "Verse", 0xff808080, tempo()).isValid());
        return f.doc.getPlacements().front().id;
    }

    bool sectionKey(synth::PlacementId id, const juce::KeyPress& key) {
        auto& strip = panel->getSectionStrip();
        strip.selectPlacement(id);
        return strip.keyPressed(key);
    }

    int songSample(double beat) const { return (int)std::llround(seconds(beat) * kSampleRate); }

    void expectHeard(const std::vector<Heard>& pieces, double songEnd) {
        f.publishAndPump();
        ASSERT_TRUE(f.driver->getTransport().play());
        const auto out = f.render(songSample(songEnd) / kBlockSize + 2);
        constexpr int kRamp = 256; // past the edge declick
        for (const auto& piece : pieces) {
            const int from = songSample(piece.from), to = songSample(piece.to);
            const auto source = (juce::int64)std::llround(piece.sourceSeconds * kSampleRate);
            int bad = 0;
            for (int i = from + kRamp; i < to - kRamp; ++i)
                bad += std::abs(out.getSample(0, i) - sourceSample(source + i - from, 0)) > 1.0e-4f ? 1 : 0;
            EXPECT_EQ(bad, 0) << "beats " << piece.from << " to " << piece.to << " should read the file from "
                              << piece.sourceSeconds << " s";
        }
    }
};

const juce::KeyPress kDuplicateSection('d', juce::ModifierKeys::commandModifier, 0);
const juce::KeyPress kDeleteSection(juce::KeyPress::deleteKey);

} // namespace

// Regression test for FRO3333: deleting a range after a tempo change kept audio from the wrong place in the file.
TEST(TempoChangeEdits, DeletingARangeKeepsTheAudioOnBothSides) {
    TempoSong song(2.0, 8.0);
    song.range(3.0, 4.0, RangeChoice::Delete);
    song.expectHeard({{2.0, 3.0, 0.0}, {4.0, 8.0, songSeconds(4) - songSeconds(2)}}, 8.0);
}

TEST(TempoChangeEdits, DeletingARangeAndClosingTheGapKeepsTheAudio) {
    TempoSong song(2.0, 8.0);
    song.range(3.0, 4.0, RangeChoice::DeleteCloseGap);
    song.expectHeard({{2.0, 3.0, 0.0}, {3.0, 7.0, songSeconds(4) - songSeconds(2)}}, 7.0);
}

TEST(TempoChangeEdits, MakingASectionLeavesTheSoundAsItWas) {
    TempoSong song(2.0, 8.0);
    song.range(3.0, 4.0, RangeChoice::MakeSection);
    song.expectHeard({{2.0, 8.0, 0.0}}, 8.0);
}

// The copy is taken at 60 bpm and lands at 120 bpm.
TEST(TempoChangeEdits, ACopiedRangePastesTheSameAudioUnderAnotherTempo) {
    TempoSong song(2.0, 8.0);
    song.panel->getClipLaneArea().setRange(song.f.trackId, 4.0, song.f.trackId, 5.0);
    ASSERT_TRUE(song.panel->copyRange());
    ASSERT_TRUE(song.panel->pasteClipsAtPlayhead());
    song.expectHeard({{0.0, 1.0, songSeconds(4) - songSeconds(2)}, {2.0, 8.0, 0.0}}, 8.0);
}

TEST(TempoChangeEdits, APasteThatGrowsASectionKeepsTheAudioItPushesAlong) {
    TempoSong song(0.0, 8.0);
    const auto midi = song.f.doc.addTrack(TrackKind::Midi, "Notes");
    const auto riff = song.f.doc.addClip(midi, 20.0, 2.0, "Riff");
    song.emptySection(3.0, 4.0);
    song.panel->getClipSelection().setSelection({riff});
    ASSERT_TRUE(song.panel->copySelectedClips());
    song.f.driver->getTransport().locateBeat(3.0);
    song.f.driver->renderBlocks(1);
    ASSERT_TRUE(song.panel->pasteClipsAtPlayhead(true));
    ASSERT_DOUBLE_EQ(song.f.doc.getSections().front().lengthBeats, 2.0);
    song.f.driver->getTransport().stop();
    song.f.driver->getTransport().locateBeat(0.0);
    song.f.driver->renderBlocks(1);
    song.expectHeard({{0.0, 4.0, 0.0}, {5.0, 9.0, songSeconds(4)}}, 9.0);
}

TEST(TempoChangeEdits, DuplicatingASectionCopiesItsAudio) {
    TempoSong song(1.0, 8.0);
    const auto verse = song.section(3.0, 4.0);
    ASSERT_TRUE(song.sectionKey(verse, kDuplicateSection));
    song.expectHeard(
        {{1.0, 4.0, 0.0}, {4.0, 5.0, songSeconds(3) - songSeconds(1)}, {5.0, 9.0, songSeconds(4) - songSeconds(1)}},
        9.0);
}

// The clip starts before the section, so it is not the section's: the duplicate only cuts it and pushes the rest on.
TEST(TempoChangeEdits, DuplicatingASectionKeepsTheAudioItCuts) {
    TempoSong song(1.0, 8.0);
    const auto verse = song.emptySection(3.0, 4.0);
    ASSERT_TRUE(song.sectionKey(verse, kDuplicateSection));
    song.expectHeard({{1.0, 4.0, 0.0}, {5.0, 9.0, songSeconds(4) - songSeconds(1)}}, 9.0);
}

TEST(TempoChangeEdits, DeletingASectionKeepsTheAudioAroundIt) {
    TempoSong song(1.0, 8.0);
    const auto verse = song.emptySection(3.0, 4.0);
    ASSERT_TRUE(song.sectionKey(verse, kDeleteSection));
    song.expectHeard({{1.0, 3.0, 0.0}, {4.0, 8.0, songSeconds(4) - songSeconds(1)}}, 8.0); // the bars stay empty
}

TEST(TempoChangeEdits, MovingASectionKeepsTheAudioItCuts) {
    TempoSong song(1.0, 8.0);
    const auto verse = song.emptySection(3.0, 4.0);
    song.changeBackAtBeatFive();
    ASSERT_TRUE(song.f.doc.movePlacement(verse, 6.0, synth::SectionDropMode::MakeRoom, song.tempo()));
    song.expectHeard({{1.0, 3.0, 0.0}, {3.0, 6.0, song.fileAt(4)}, {7.0, 8.0, song.fileAt(7)}}, 8.0);
}

TEST(TempoChangeEdits, MovingTwoSectionsTogetherKeepsTheAudioTheyCut) {
    TempoSong song(1.0, 8.0);
    const auto ids = song.emptySections({{2.0, 3.0}, {3.0, 4.0}});
    song.changeBackAtBeatFive();
    ASSERT_TRUE(song.f.doc.movePlacementsTogether(ids, 5.0, synth::SectionDropMode::MakeRoom, song.tempo()));
    song.expectHeard({{1.0, 2.0, 0.0}, {2.0, 5.0, song.fileAt(4)}, {7.0, 8.0, song.fileAt(7)}}, 8.0);
}

// The section chained after the deleted one closes up to it, so everything past the chain is cut a second time.
TEST(TempoChangeEdits, DeletingASectionBeforeAnotherKeepsTheAudioPastThem) {
    TempoSong song(1.0, 8.0);
    const auto ids = song.emptySections({{4.0, 5.0}, {5.0, 6.0}});
    song.changeBackAtBeatFive();
    ASSERT_TRUE(song.f.doc.deletePlacementAndBars(ids.front(), song.tempo()));
    song.expectHeard({{1.0, 4.0, 0.0}, {4.0, 5.0, song.fileAt(5)}, {6.0, 8.0, song.fileAt(6)}}, 8.0);
}
