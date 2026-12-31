// ClashScanSession.cpp -- the whole-song clash scan's render. The suspend, start and restore steps are StemSession's,
// in its order (docs/architecture/audio-engine.md#bounceexport says why each is where it is).
#include "ClashScanSession.h"

#include "AudioEngine/AudioEngine.h"
#include "BounceGuards.h"
#include "OfflineTransportDriver.h"
#include "Timeline/AudioClipStreamer.h"

#include <algorithm>
#include <cmath>

namespace synth {

namespace {
constexpr double kFileTimeoutMs = 2000.0; // as an export waits before it renders a block without its file
constexpr int kFileWaitMs = 4;            // of that in one go, so the window keeps answering
} // namespace

ClashScanSession::Point::Point(const std::shared_ptr<ListenTap>& source)
    : tap(source)
    , listening(source)
    , spectrum(source) {}

ClashScanSession::ClashScanSession(AudioEngine& engine, const std::vector<std::shared_ptr<ListenTap>>& taps,
                                   const ClashScanOptions& options)
    : engine_(engine)
    , options_(options) {
    auto& transport = engine_.getTransport();
    auto& graph = engine_.getGraph();
    metronomeGuard_ = std::make_unique<MetronomeForceOffGuard>(engine_.getMetronome(), engine_.getSoundPreview());

    previousSampleRate_ = graph.getSampleRate();
    previousBlockSize_ = graph.getBlockSize();
    previousInputChannels_ = graph.getTotalNumInputChannels();
    previousOutputChannels_ = graph.getTotalNumOutputChannels();

    deviceWasAttached_ = engine_.suspendDeviceCallback();
    externalMidiGuard_ = std::make_unique<ExternalMidiSuspendGuard>(engine_);
    liveLoudnessGuard_ = std::make_unique<MasterLoudnessSuspendGuard>(engine_.getMasterLoudness());
    auditionGuard_ = std::make_unique<AuditionSuspendGuard>(transport);
    driver_ = std::make_unique<OfflineTransportDriver>(engine_, options_.sampleRate, options_.blockSize,
                                                       options_.numChannels);

    readings_.map = std::make_shared<const TempoMapData>(transport.getTempoMap());
    readings_.endBeat = options_.endBeat;
    endSeconds_ = readings_.map->secondsFromBeat(options_.endBeat);
    windowSeconds_ = ListenTap::windowSizeFor(options_.sampleRate) / options_.sampleRate;
    blocksPerHop_ = std::max(1, (int)std::lround(kHopSeconds * options_.sampleRate / options_.blockSize));
    blocksExpected_ = std::max<std::int64_t>(
        1, (std::int64_t)std::ceil((endSeconds_ + 0.5 * windowSeconds_) * options_.sampleRate / options_.blockSize));

    points_.reserve(taps.size());
    for (const auto& tap : taps)
        points_.emplace_back(tap);
    readings_.levels.resize(points_.size());
    const auto hops = (std::size_t)(blocksExpected_ / blocksPerHop_ + 2);
    readings_.hops.reserve(hops);
    for (auto& levels : readings_.levels)
        levels.reserve(hops);

    transport.stop();
    startListening();
    beforePpq_ = transport.getPositionSnapshot().ppq; // after a block, so a locate made just now is in it
    transport.disableLoopForRender();
    transport.locateBeat(0.0);
    transport.play();
    nextBpm_ = readings_.map->bpmAtBeat(0.0);
}

ClashScanSession::~ClashScanSession() { restore(); }

// A tap learns the rate from a first block and makes room for it at the next read, so one stopped block goes ahead of
// the song. The window then starts over: what the tap held of the live sound is not part of the song.
void ClashScanSession::startListening() {
    driver_->streamBlocks(1, {});
    for (auto& point : points_) {
        point.spectrum.update(0.0);
        point.tap->restartWindow();
    }
}

double ClashScanSession::getProgress() const noexcept {
    return done_ ? 1.0 : std::min(1.0, (double)blocksRendered_ / (double)blocksExpected_);
}

void ClashScanSession::step(double budgetMs) {
    const double until = juce::Time::getMillisecondCounterHiRes() + budgetMs;
    while (!done_ && !restored_) {
        if (!audioIsReady())
            return;
        renderBlock();
        if (juce::Time::getMillisecondCounterHiRes() >= until)
            return;
    }
}

// StemSession's gate, but giving the message thread back between short waits.
bool ClashScanSession::audioIsReady() {
    auto& streamer = engine_.getAudioClipStreamer();
    if (streamer.waitUntilPrimed(nextBeat_, nextBpm_, options_.sampleRate, options_.blockSize, kFileWaitMs,
                                 &engine_.getTransport().getTempoMap())) {
        waitingSinceMs_ = -1.0;
        return true;
    }
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (waitingSinceMs_ < 0.0)
        waitingSinceMs_ = now;
    if (now - waitingSinceMs_ < kFileTimeoutMs)
        return false;
    waitingSinceMs_ = -1.0;
    ++readings_.streamDropouts;
    return true;
}

void ClashScanSession::renderBlock() {
    bool playing = false;
    driver_->streamBlocks(1, [this, &playing](const juce::AudioBuffer<float>&, const BlockTimeInfo& info) {
        playing = info.playing;
        nextBeat_ = info.endPpq;
        nextBpm_ = info.bpm;
    });
    ++blocksRendered_;
    if (!playing) {
        lostTransport_ = done_ = true;
        return;
    }
    if (++blocksInHop_ >= blocksPerHop_) {
        blocksInHop_ = 0;
        readHop();
    }
}

// The window just read ends at the playhead, so what it tells is about its middle: half a window ago.
void ClashScanSession::readHop() {
    const double step = blocksPerHop_ * options_.blockSize / options_.sampleRate;
    for (auto& point : points_)
        point.spectrum.update(step);
    const double now = readings_.map->secondsFromBeat(nextBeat_);
    const double centre = now - 0.5 * windowSeconds_;
    if (centre >= endSeconds_) {
        done_ = true;
        return;
    }
    if (now < windowSeconds_)
        return; // no full window of the song yet
    readings_.hops.push_back({readings_.map->beatFromSeconds(now - windowSeconds_),
                              readings_.map->beatFromSeconds(centre), nextBeat_, windowSeconds_, step});
    for (std::size_t i = 0; i < points_.size(); ++i)
        readings_.levels[i].push_back(points_[i].spectrum.bands());
}

void ClashScanSession::restore() {
    if (restored_)
        return;
    restored_ = true;
    points_.clear(); // stops listening before the block below

    auto& transport = engine_.getTransport();
    transport.stop();
    transport.restoreLoopAfterRender();
    transport.locateBeat(beforePpq_);
    driver_->streamBlocks(1, {});

    externalMidiGuard_.reset();
    liveLoudnessGuard_.reset();
    auditionGuard_.reset();
    if (deviceWasAttached_)
        engine_.resumeDeviceCallback();
    else if (previousSampleRate_ > 0.0 && previousBlockSize_ > 0)
        engine_.prepareOffline(previousSampleRate_, previousBlockSize_, previousInputChannels_,
                               previousOutputChannels_);
    metronomeGuard_.reset();
    driver_.reset();
}

} // namespace synth
