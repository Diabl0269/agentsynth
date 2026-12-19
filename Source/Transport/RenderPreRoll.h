#pragma once

#include "BounceExporter.h"
#include "StemExporter.h"
#include "TempoMap.h"
#include "TransportDoc.h"

namespace synth {

// What a render to audio / freeze plays, unwritten, before its first written block so its first notes sound as they do
// in playback (docs/timeline/render-to-audio.md#what-is-rendered). Filled into StemSessionOptions by the caller.
// The most blocks any pre-roll plays (about 8 s at 512 samples and 44.1 kHz is 690).
constexpr int kMaxPreRollBlocks = 20000;

struct RenderPreRollPlan {
    bool active = false;
    int blocks = 0;         // whole blocks played before the first written one
    double startBeat = 0.0; // where the pre-roll starts
    double wrapBeat = 0.0;  // where it ends: the render's start (preceding bars) or the loop end (a looped range)
    bool loopWrap = false;  // wrapBeat is the loop end: the transport's own loop wrap carries the pre-roll to the start
};

struct RenderPreRollInput {
    double startBeat = 0.0; // the render range
    double endBeat = 0.0;
    bool looping = false; // the transport's loop
    double loopStartBeat = 0.0;
    double loopEndBeat = 0.0;
    double sampleRate = 44100.0;
    int blockSize = 512;
    double maxSeconds = 8.0; // the longest pre-roll
};

// Pure. A range that is the transport's loop (starts on its start, ends inside it) pre-rolls the end of the loop and
// wraps into the range, as the second pass of a loop sounds; any other range pre-rolls the music before it. The length
// is a whole number of blocks ending exactly on the wrap (in samples, as the transport counts them), so the first
// written block starts exactly at the range's start. None when less than one block would play.
RenderPreRollPlan planRenderPreRoll(const TempoMapData& tempo, const RenderPreRollInput& input);

// Test seam: a test turns the pre-roll off to hear and measure the render as it was without one. On by default.
bool& renderPreRollEnabledForTest();

// Plans the pre-roll for the render `options` describes against the transport's loop and puts it in `session`.
void applyRenderPreRoll(StemSessionOptions& session, const TransportDoc& transport, const TempoMapData& tempo,
                        const BounceOptions& options);

} // namespace synth
