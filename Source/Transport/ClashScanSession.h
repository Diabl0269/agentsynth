#pragma once

#include "AudioEngine/Listening/ChannelSpectrum.h"
#include "AudioEngine/Listening/ClashScanResult.h"
#include <cstdint>
#include <memory>
#include <vector>

class AudioEngine;

namespace synth {

class OfflineTransportDriver;
struct AuditionSuspendGuard;
struct ExternalMidiSuspendGuard;
class MasterLoudnessSuspendGuard;
struct MetronomeForceOffGuard;

struct ClashScanOptions {
    double endBeat = 0.0; // the scan runs from beat 0 to here
    double sampleRate = 44100.0;
    int blockSize = 512;
    int numChannels = 2;
};

/** StemSession's sibling that listens instead of writing files: plays the song once, faster than realtime, and keeps
 *  every listen point's levels (docs/architecture/channel-listening.md#scanning-the-whole-song). MESSAGE THREAD.
 *  The device callback is detached from the constructor until restore() or the destructor. */
class ClashScanSession {
public:
    static constexpr double kHopSeconds = 0.05;

    /** Holds the taps, never a node or a module, so the graph may change after restore(). */
    ClashScanSession(AudioEngine& engine, const std::vector<std::shared_ptr<ListenTap>>& taps,
                     const ClashScanOptions& options);
    ~ClashScanSession();

    /** Renders for about `budgetMs`, always at least one block unless an audio clip's file is still being read. */
    void step(double budgetMs);
    /** The whole song is read, or the transport stopped under the scan (see lostTransport()). */
    bool isDone() const noexcept { return done_; }
    bool lostTransport() const noexcept { return lostTransport_; }
    double getProgress() const noexcept; // 0..1, never backwards

    /** Puts the transport, the loop, the playhead and the device back. Idempotent. */
    void restore();
    ScanReadings takeReadings() { return std::move(readings_); }

private:
    struct Point {
        explicit Point(const std::shared_ptr<ListenTap>& tap);
        std::shared_ptr<ListenTap> tap;
        ListenHandle listening;
        ChannelSpectrum spectrum;
    };
    void startListening();
    bool audioIsReady();
    void renderBlock();
    void readHop();

    AudioEngine& engine_;
    ClashScanOptions options_;
    std::vector<Point> points_;
    ScanReadings readings_;

    std::unique_ptr<MetronomeForceOffGuard> metronomeGuard_;
    std::unique_ptr<ExternalMidiSuspendGuard> externalMidiGuard_;
    std::unique_ptr<MasterLoudnessSuspendGuard> liveLoudnessGuard_;
    std::unique_ptr<AuditionSuspendGuard> auditionGuard_;
    std::unique_ptr<OfflineTransportDriver> driver_;

    double beforePpq_ = 0.0;
    bool deviceWasAttached_ = false;
    double previousSampleRate_ = 0.0;
    int previousBlockSize_ = 0, previousInputChannels_ = 0, previousOutputChannels_ = 0;

    int blocksPerHop_ = 1, blocksInHop_ = 0;
    double windowSeconds_ = 0.0, endSeconds_ = 0.0;
    double nextBeat_ = 0.0, nextBpm_ = 120.0;
    std::int64_t blocksRendered_ = 0, blocksExpected_ = 1;
    double waitingSinceMs_ = -1.0; // -1: not waiting for a file
    bool done_ = false, lostTransport_ = false, restored_ = false;
};

} // namespace synth
