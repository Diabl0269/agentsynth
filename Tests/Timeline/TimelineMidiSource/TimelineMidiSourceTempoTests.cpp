// A loop that runs across a tempo change: every note sounds once per pass, at the same place in each pass.

#include "TimelineMidiSourceTestHelpers.h"

// Loop [2, 6) crosses bar 2, where 120 bpm drops to 60: 2 beats of 24000 samples, then 2 of 48000.
TEST(TimelineMidiSourceTest, ALoopAcrossATempoChangePlaysEveryNoteOncePerPass) {
    Doc doc;
    for (int beat = 2; beat < 6; ++beat)
        ASSERT_TRUE(doc.doc.addNote(doc.clipId, makeNote(beat, 60 + beat, 0.5)).isValid());
    const auto snapshot = doc.snapshot();

    Harness h;
    synth::TempoChangeList changes;
    changes.put({1, 60.0, 0, 0});
    ASSERT_TRUE(h.transport.setTempoChanges(changes));
    ASSERT_TRUE(h.transport.setLoop(2.0, 6.0, true));
    ASSERT_TRUE(h.transport.locateBeat(2.0));
    ASSERT_TRUE(h.transport.play());

    constexpr int kPass = 2 * 24000 + 2 * 48000;
    std::map<int, std::vector<std::int64_t>> onsets;
    std::int64_t elapsed = 0;
    for (; elapsed + kBlock <= 3 * kPass - kBlock; elapsed += kBlock)
        for (const auto& event : h.renderBlock(snapshot.get()))
            if (event.isNoteOn)
                onsets[event.pitch].push_back(elapsed + event.sample);

    const std::vector<std::int64_t> expected{0, 24000, 48000, 96000};
    for (int beat = 2; beat < 6; ++beat) {
        const auto& at = onsets[60 + beat];
        ASSERT_EQ(at.size(), 3u) << "beat " << beat;
        for (int pass = 0; pass < 3; ++pass)
            EXPECT_NEAR((double)at[(size_t)pass], (double)(expected[(size_t)beat - 2] + pass * kPass), kBlock)
                << "beat " << beat << " pass " << pass;
    }
}
