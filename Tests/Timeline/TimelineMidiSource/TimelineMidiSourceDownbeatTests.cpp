// The note exactly at the loop start sounds once on every pass, wherever the wrap falls in a block: inside it, on its
// last sample, or exactly at its end, and also when the loop start is no whole number of samples, so the pass starts at
// the nearest sample. A note exactly at the loop end belongs to what follows the loop and never sounds.

#include "TimelineMidiSourceTestHelpers.h"

namespace {

struct LoopCase {
    double bpm, startBeat, lengthBeats;
    int block;
};

struct Passes {
    int folds = 0;
    int foldsAtBlockEnd = 0;
    int downbeats = 0;
    int pastTheEnd = 0;
};

Passes playPasses(const LoopCase& c, int folds) {
    Doc doc;
    doc.doc.addNote(doc.clipId, makeNote(c.startBeat, 36, 0.1));
    doc.doc.addNote(doc.clipId, makeNote(c.startBeat + c.lengthBeats, 38, 0.1));
    const auto snapshot = doc.snapshot();
    Harness h;
    h.transport.setBpm(c.bpm);
    EXPECT_TRUE(h.transport.setLoop(c.startBeat, c.startBeat + c.lengthBeats, true));
    EXPECT_TRUE(h.transport.play());
    Passes out;
    const auto render = [&] {
        for (const auto& e : h.renderBlock(snapshot.get(), c.block)) {
            out.downbeats += e.isNoteOn && e.pitch == 36 ? 1 : 0;
            out.pastTheEnd += e.isNoteOn && e.pitch == 38 ? 1 : 0;
        }
        const auto& info = h.transport.getCurrentBlockInfo();
        out.foldsAtBlockEnd += info.wrapsAtBlockEnd ? 1 : 0;
        out.folds += info.wrapsAtBlockEnd || info.loopWrapSample >= 0 ? 1 : 0;
    };
    while (out.folds < folds)
        render();
    // Into the last pass, but not to its end, so the downbeat of a fold on a block's end is counted too.
    const int tail = (int)(0.3 * 60.0 * kSampleRate / c.bpm) / c.block + 1;
    for (int i = 0; i < tail; ++i)
        render();
    return out;
}

} // namespace

TEST(TimelineMidiSourceDownbeat, SoundsOncePerPassWhereverTheLoopEndFallsInABlock) {
    int atBlockEnd = 0;
    for (const double bpm : {97.0, 120.0, 133.0, 140.0, 173.0, 91.7})
        for (const double start : {0.0, 1.0, 2.0, 3.0})
            for (const double length : {0.5, 1.0, 4.0})
                for (const int block : {32, 64, 480, 512}) {
                    const auto passes = playPasses({bpm, start, length, block}, 60);
                    atBlockEnd += passes.foldsAtBlockEnd;
                    EXPECT_EQ(passes.downbeats, passes.folds + 1)
                        << bpm << " bpm, loop from " << start << " for " << length << " beats, block " << block;
                    EXPECT_EQ(passes.pastTheEnd, 0)
                        << bpm << " bpm, loop from " << start << " for " << length << " beats, block " << block;
                }
    EXPECT_GT(atBlockEnd, 100) << "the sweep must reach loops that end exactly on a block's end";
}
