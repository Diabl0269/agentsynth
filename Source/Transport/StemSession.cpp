#include "StemSession.h"

#include "AudioEngine/AudioEngine.h"
#include "BounceGuards.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "Mixer/TrackChannelLink.h"
#include "Modules/TimelineAudioSourceModule.h"
#include "OfflineTransportDriver.h"
#include "PathLatency.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <cmath>

namespace synth {

std::vector<StemStripEntry> collectStemStrips(juce::AudioProcessorGraph& graph) {
    std::vector<StemStripEntry> result;
    for (auto* node : graph.getNodes()) {
        if (node == nullptr)
            continue;
        if (auto* strip = dynamic_cast<ChannelStripModule*>(node->getProcessor()))
            result.push_back({node->nodeID, strip});
    }
    // "else node id" (docs/mixer/stem-export.md) - this ENUMERATION ORDER still has no dependency on the
    // timeline/track model, so node id ascending is the stable order available at this layer. That
    // stability is only WITHIN one export: node ids are reassigned whenever the graph is rebuilt from
    // JSON (e.g. an undo/redo that crosses a rebuild - MixerSoloTests.UndoRedoAcrossAGraphRebuildSettlesTheGate
    // is the proof such rebuilds happen), so "NN" numbering a given strip is not itself a
    // cross-session guarantee, only a per-export one. STEM NAMING (the "<name>" half of
    // "NN - <name>.<ext>") is a separate concern, resolved in StemSession's constructor below, and
    // that part DOES optionally look at a synth::TimelineDoc - see its own comment.
    std::sort(result.begin(), result.end(),
              [](const StemStripEntry& a, const StemStripEntry& b) { return a.nodeId.uid < b.nodeId.uid; });
    return result;
}

namespace {

// Same safety cap and prime timeout as BounceSession - see that file's own comments.
constexpr juce::int64 kMaxRangeBlocks = 1 << 20;
constexpr int kPrimeTimeoutMs = 2000;

StemResult failure(juce::String message) {
    StemResult result;
    result.ok = false;
    result.message = std::move(message);
    return result;
}

// ---- Stem file names (docs/mixer/stem-export.md), off the TRACK that feeds each strip -----------------

// The stem NAME for the strip at `stripId` (the part between "NN - " and the extension),
// docs/mixer/stem-export.md. `number` is the strip's own 1-based export position, reused verbatim for the
// "Channel N" fallback so it always agrees with the file's own "NN" prefix. Exactly one upstream
// track source resolving to a non-empty TimelineDoc track name wins; zero, several, or an
// unresolvable/untracked source all fall back, which is also what keeps every name legal and
// unique on its own (the "NN - " prefix already makes the full FILE name unique regardless - see
// docs/mixer/stem-export.md - so no separate de-duplication pass is needed here even when two different
// tracks share a user-given name).
//
// The walk itself (which tracks feed this strip) and the one-feeder-wins naming rule are
// synth::channelDisplayName (Source/Mixer/TrackChannelLink.h), shared with the track <-> channel
// link rule decides the same way - see that file. With no TimelineDoc at all (a graph built
// directly by a test), there is no name to find and every strip keeps its "Channel N" fallback.
//
// ChannelStripModule carries a persisted, user-given name of its own
// (ChannelStripModule::getStripName()) - set from the mixer column header's inline rename. That
// name wins ahead of everything below whenever it's set (non-empty); empty (unset, and every
// strip that predates the name) falls through to exactly the track-walk/bus-fallback rule this
// function already had, unchanged (see docs/mixer/panel.md).
juce::String stemStripName(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID stripId, int number,
                           const TimelineDoc* timelineDoc) {
    if (auto* node = graph.getNodeForId(stripId)) {
        if (auto* strip = dynamic_cast<ChannelStripModule*>(node->getProcessor());
            strip != nullptr && strip->getStripName().isNotEmpty())
            return strip->getStripName();
    }

    // A group/send bus is a ChannelStrip too, so collectStemStrips picks it up with no change at
    // all - but it has no feeding track, so "Channel N" would be a lie about what the file holds.
    // Its fallback is "Bus N" instead (MixerSends.h). A bus that IS also fed by a track directly
    // still takes the track name below, same as any other strip
    // (see docs/mixer/sends-and-buses.md).
    const juce::String fallback =
        isBusStrip(graph, stripId) ? busFallbackName(graph, stripId) : "Channel " + juce::String(number);
    if (timelineDoc == nullptr)
        return fallback;
    return channelDisplayName(graph, stripId, *timelineDoc, fallback);
}

} // namespace

StemSession::StemSession(AudioEngine& engine, const juce::File& destinationFolder, const BounceOptions& options,
                         const BounceExporter::ProgressCallback& progress, const TimelineDoc* timelineDoc,
                         const StemSessionOptions& sessionOptions)
    : engine_(engine)
    , destinationFolder_(destinationFolder)
    , options_(options)
    , sessionOptions_(sessionOptions)
    , progress_(progress)
    , nextBlockBeat_(options.startBeat) {
    if (const auto problem = validateBounceOptions(options_); problem.isNotEmpty()) {
        setupFailed_ = true;
        setupResult_ = failure(problem);
        return;
    }
    if (destinationFolder_ == juce::File()) {
        setupFailed_ = true;
        setupResult_ = failure("No destination folder was given.");
        return;
    }
    if (destinationFolder_.exists() && !destinationFolder_.isDirectory()) {
        setupFailed_ = true;
        setupResult_ = failure("\"" + destinationFolder_.getFullPathName() + "\" is not a folder.");
        return;
    }

    auto& transport = engine_.getTransport();
    auto& graph = engine_.getGraph();

    metronomeGuard_ = std::make_unique<MetronomeForceOffGuard>(engine_.getMetronome(), engine_.getSoundPreview());

    // ---- Everything that has to go back afterwards, read before anything is disturbed ----
    const auto before = transport.getPositionSnapshot();
    beforeLoopStartPpq_ = before.loopStartPpq;
    beforeLoopEndPpq_ = before.loopEndPpq;
    beforeLooping_ = before.looping;
    beforePpq_ = before.ppq;
    previousSampleRate_ = graph.getSampleRate();
    previousBlockSize_ = graph.getBlockSize();
    previousInputChannels_ = graph.getTotalNumInputChannels();
    previousOutputChannels_ = graph.getTotalNumOutputChannels();

    deviceWasAttached_ = engine_.suspendDeviceCallback();
    externalMidiGuard_ = std::make_unique<ExternalMidiSuspendGuard>(engine_);
    liveLoudnessGuard_ = std::make_unique<MasterLoudnessSuspendGuard>(engine_.getMasterLoudness());
    auditionGuard_ = std::make_unique<AuditionSuspendGuard>(transport);
    // Before the driver re-prepares the graph: a freshly prepared strip adopts its parameters without a fade, so an
    // un-muted source sounds from the first sample instead of fading in.
    unmuteRequestedStrips(graph);

    // Constructing the driver re-prepares the whole graph at the render format - strips' pointers
    // stay valid across this (the graph itself is not cleared), so enumerating and sizing tap
    // buffers afterward, against the settled options_.blockSize, is correct either way.
    driver_ = std::make_unique<OfflineTransportDriver>(engine_, options_.sampleRate, options_.blockSize,
                                                       options_.numChannels);

    // ---- No strips means nothing to export - fail before touching the destination folder ----
    auto entries = collectStemStrips(graph);
    if (!sessionOptions_.onlyStrips.empty() || !sessionOptions_.onlySources.empty()) {
        const auto& wanted = sessionOptions_.onlyStrips;
        entries.erase(std::remove_if(entries.begin(), entries.end(),
                                     [&wanted](const StemStripEntry& entry) {
                                         return std::find(wanted.begin(), wanted.end(), entry.nodeId) == wanted.end();
                                     }),
                      entries.end());
    }
    // Tracks with no channel: one entry per wanted "Track Audio" node, after the strips.
    std::vector<StemStripEntry> sourceEntries;
    for (const auto& id : sessionOptions_.onlySources)
        if (auto* node = graph.getNodeForId(id))
            if (auto* source = dynamic_cast<TimelineAudioSourceModule*>(node->getProcessor()))
                sourceEntries.push_back({id, nullptr, source});
    entries.insert(entries.end(), sourceEntries.begin(), sourceEntries.end());
    if (entries.empty()) {
        restoreTransportAndEngine();
        setupFailed_ = true;
        setupResult_ = failure(StemExporter::kNoChannelsMessage);
        return;
    }

    if (!destinationFolder_.isDirectory()) {
        const auto folderResult = destinationFolder_.createDirectory();
        if (folderResult.failed()) {
            restoreTransportAndEngine();
            setupFailed_ = true;
            setupResult_ = failure("Could not create \"" + destinationFolder_.getFullPathName() + "\".");
            return;
        }
    }

    // ---- One writer per strip, on a sibling temp file each, inside the destination folder ----
    const juce::String extension = fileExtensionFor(options_.format);
    // Wide enough that "07" doesn't need to become "007" once an 8th strip exists, but never
    // narrower than 2 digits even for a 1-strip export - see docs/mixer/stem-export.md.
    const int nameWidth = juce::jmax(2, juce::String((int)entries.size()).length());

    stems_.reserve(entries.size()); // pointers into stems_[i].tapBuffer are armed below and must
                                    // never move once a tap holds one - see the class comment.
    for (std::size_t i = 0; i < entries.size(); ++i) {
        StemWriter sw;
        sw.nodeId = entries[i].nodeId;
        sw.strip = entries[i].strip;
        sw.source = entries[i].source;
        const auto number = juce::String((int)i + 1).paddedLeft('0', nameWidth);
        // Named after the track that feeds this strip, not the strip's own graph-node
        // instance name (that used to be "Channel Strip N" - distinct across strips, but useless) -
        // see stemStripName's own comment.
        const auto legalName = juce::File::createLegalFileName(
            entries[i].source != nullptr ? "Track " + juce::String((int)i + 1)
                                         : stemStripName(graph, entries[i].nodeId, (int)i + 1, timelineDoc));
        sw.finalFile = destinationFolder_.getChildFile(number + " - " + legalName + "." + extension);
        sw.tapBuffer.setSize(2, options_.blockSize);
        sw.tapBuffer.clear();

        sw.temporary = std::make_unique<juce::TemporaryFile>(sw.finalFile);
        std::unique_ptr<juce::FileOutputStream> stream(sw.temporary->getFile().createOutputStream());
        if (stream == nullptr || stream->failedToOpen()) {
            restoreTransportAndEngine();
            setupFailed_ = true;
            setupResult_ = failure("Could not open \"" + sw.finalFile.getFullPathName() + "\" for writing.");
            return;
        }

        sw.writer = createBounceWriter(options_, stream.get(), 2u);
        if (sw.writer == nullptr) {
            restoreTransportAndEngine();
            setupFailed_ = true;
            setupResult_ = failure("Could not create an audio writer for the requested format.");
            return;
        }
        stream.release(); // the writer owns the stream from here

        stems_.push_back(std::move(sw));
    }

    // A strip behind a latent effect sounds late against one without, and the graph only evens that out where they
    // meet, past the taps. Each file drops its own strip's delay instead. A strip's INPUT tap keeps it: that recording
    // is played back at the very same point, ahead of the same compensation.
    if (!sessionOptions_.tapStripInput) {
        PathLatency latency(graph);
        int latest = 0;
        for (auto& stem : stems_) {
            stem.skipRemaining = latency.at(stem.nodeId);
            latest = juce::jmax(latest, stem.skipRemaining);
        }
        flushBlocks_ = (latest + options_.blockSize - 1) / options_.blockSize;
    }

    // Every writer opened cleanly - only now arm the taps. A partial failure above must never leave
    // any strip's tap pointing at a buffer this session is about to destroy.
    for (auto& stem : stems_) {
        if (stem.source != nullptr)
            stem.source->setOutputTapBuffer(&stem.tapBuffer);
        else if (sessionOptions_.tapStripInput)
            stem.strip->setInputTapBuffer(&stem.tapBuffer);
        else if (sessionOptions_.tapBeforeSolo)
            stem.strip->setLiveTapBuffer(&stem.tapBuffer);
        else
            stem.strip->setStemTapBuffer(&stem.tapBuffer);
    }

    // ---- How long this is expected to be, for the progress fraction ----
    const double bpm = before.bpm > 0.0 ? before.bpm : 120.0;
    nextBlockBpm_ = bpm;
    const auto& tempoMap = transport.getTempoMap();
    const double rangeSamples =
        tempoMap.hasTempoChanges()
            ? (tempoMap.secondsFromBeat(options_.endBeat) - tempoMap.secondsFromBeat(options_.startBeat)) *
                  options_.sampleRate
            : (options_.endBeat - options_.startBeat) * 60.0 * options_.sampleRate / bpm;
    const juce::int64 expectedRangeBlocks = (juce::int64)std::ceil(rangeSamples / (double)options_.blockSize);
    const juce::int64 tailBlocksTotal =
        (juce::int64)std::ceil(options_.tailSeconds * options_.sampleRate / (double)options_.blockSize);
    preRollBlocksRemaining_ = juce::jmax(0, sessionOptions_.preRollBlocks);
    expectedTotalSamples_ =
        (preRollBlocksRemaining_ + expectedRangeBlocks + tailBlocksTotal) * (juce::int64)options_.blockSize;
    // Whole blocks overshoot the range. A file that becomes a clip the range long must not: the extra samples make the
    // clip's end a cut edge, which plays with a second fade.
    if (sessionOptions_.endOnTheRange)
        fileLength_ = (juce::int64)std::llround(rangeSamples);

    rangeBlocksRemaining_ = (int)juce::jlimit<juce::int64>(1, kMaxRangeBlocks, expectedRangeBlocks * 2 + 64);
    tailBlocksRemaining_ = (int)juce::jmin<juce::int64>(tailBlocksTotal, kMaxRangeBlocks);

    // ---- Choreography start - identical to BounceSession's ----
    // A pre-roll starts earlier and, for a looped range, plays inside the loop so it wraps into the range like
    // playback.
    const bool preRoll = preRollBlocksRemaining_ > 0;
    transport.stop();
    if (preRoll && loopedPreRoll())
        transport.setLoop(options_.startBeat, sessionOptions_.preRollWrapBeat, true);
    else
        transport.setLoop(beforeLoopStartPpq_, beforeLoopEndPpq_, false);
    if (preRoll)
        nextBlockBeat_ = sessionOptions_.preRollStartBeat;
    transport.locateBeat(preRoll ? sessionOptions_.preRollStartBeat : options_.startBeat);
    transport.play();
}

bool StemSession::loopedPreRoll() const noexcept {
    return sessionOptions_.preRollWrapBeat > options_.startBeat + 1.0e-6;
}

StemSession::~StemSession() {
    if (!finished_)
        finish();
}

void StemSession::disarmAllTaps() noexcept {
    for (auto& stem : stems_) {
        if (stem.source != nullptr) {
            if (stem.source->getOutputTapBuffer() == &stem.tapBuffer)
                stem.source->setOutputTapBuffer(nullptr);
            continue;
        }
        if (stem.strip == nullptr)
            continue;
        // Only the tap this session armed: a live tap another owner pointed elsewhere is left alone.
        if (sessionOptions_.tapStripInput) {
            if (stem.strip->getInputTapBuffer() == &stem.tapBuffer)
                stem.strip->setInputTapBuffer(nullptr);
        } else if (sessionOptions_.tapBeforeSolo) {
            if (stem.strip->getLiveTapBuffer() == &stem.tapBuffer)
                stem.strip->setLiveTapBuffer(nullptr);
        } else {
            stem.strip->setStemTapBuffer(nullptr);
        }
    }
}

void StemSession::unmuteRequestedStrips(juce::AudioProcessorGraph& graph) {
    for (const auto& id : sessionOptions_.unmuteStrips) {
        auto* node = graph.getNodeForId(id);
        auto* strip = node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
        if (strip == nullptr || !strip->isMuted())
            continue;
        unmuted_.emplace_back(strip, true);
        strip->setMuted(false);
    }
}

void StemSession::restoreTransportAndEngine() {
    // Disarmed BEFORE the flush-block below, so that block (and anything rendered after this
    // session is gone) never writes into a buffer this session is about to destroy.
    disarmAllTaps();

    auto& transport = engine_.getTransport();
    transport.stop();
    transport.setLoop(beforeLoopStartPpq_, beforeLoopEndPpq_, beforeLooping_);
    transport.locateBeat(beforePpq_);
    if (driver_ != nullptr)
        driver_->streamBlocks(1, {});

    externalMidiGuard_.reset();
    liveLoudnessGuard_.reset();
    auditionGuard_.reset();

    for (auto& [strip, wasMuted] : unmuted_)
        strip->setMuted(wasMuted);
    unmuted_.clear();

    if (deviceWasAttached_)
        engine_.resumeDeviceCallback();
    else if (previousSampleRate_ > 0.0 && previousBlockSize_ > 0)
        engine_.prepareOffline(previousSampleRate_, previousBlockSize_, previousInputChannels_,
                               previousOutputChannels_);
}

// One rendered block into every stem, less what each still has to drop at the start and past the files' length.
bool StemSession::writeStems(int numSamples) {
    for (auto& stem : stems_) {
        const int skipped = juce::jmin(stem.skipRemaining, numSamples);
        stem.skipRemaining -= skipped;
        const int frames = (int)juce::jmin((juce::int64)(numSamples - skipped), fileLength_ - stem.framesWritten);
        if (frames <= 0)
            continue;
        if (!stem.writer->writeFromAudioSampleBuffer(stem.tapBuffer, skipped, frames))
            return false;
        stem.framesWritten += frames;
    }
    samplesWritten_ = juce::jmin(samplesWritten_ + numSamples, fileLength_);
    return true;
}

bool StemSession::stepRange(int maxBlocks) {
    if (isRangeDone())
        return true;

    // The one place audio leaves the render - every stem writer gets a slice of the SAME block, all
    // already sitting in each strip's tapBuffer by the time this fires (OfflineTransportDriver hands
    // the callback the block only after the whole graph pass, taps included, has run).
    const auto streamToWriter = [this](const juce::AudioBuffer<float>& block, const BlockTimeInfo& info) {
        if (info.bpm > 0.0)
            nextBlockBpm_ = info.bpm;
        nextBlockBeat_ = info.endPpq;

        if (cancelled_ || writeFailed_)
            return;

        if (!writeStems(block.getNumSamples())) {
            writeFailed_ = true;
            engine_.getTransport().stop();
            return;
        }

        if (progress_ && !progress_(progressFraction())) {
            cancelled_ = true;
            engine_.getTransport().stop();
        }
    };

    const auto renderRangeBlock = [this]() {
        if (cancelled_ || writeFailed_)
            return false;
        if (!engine_.getAudioClipStreamer().waitUntilPrimed(nextBlockBeat_, nextBlockBpm_, options_.sampleRate,
                                                            options_.blockSize, kPrimeTimeoutMs,
                                                            &engine_.getTransport().getTempoMap()))
            ++streamDropouts_;
        return true;
    };

    if (preRollBlocksRemaining_ > 0 && !cancelled_ && !writeFailed_) {
        maxBlocks -= stepPreRoll(maxBlocks);
        if (preRollBlocksRemaining_ > 0 && !cancelled_)
            return false;
        if (maxBlocks <= 0 && !cancelled_)
            return false;
    }

    if (!firstBlockRendered_) {
        firstBlockRendered_ = true;
        // Same reason BounceSession does this: streamToBeat reads the cross-thread position
        // snapshot, which the constructor's locate has not reached yet on the very first tick.
        driver_->streamBlocks(1, streamToWriter, renderRangeBlock);
        maxBlocks = juce::jmax(0, maxBlocks - 1);
    }

    if (!cancelled_ && !writeFailed_ && nextBlockBeat_ < options_.endBeat && maxBlocks > 0 &&
        rangeBlocksRemaining_ > 0) {
        const int thisCall = juce::jmin(maxBlocks, rangeBlocksRemaining_);
        const int rendered = driver_->streamToBeat(options_.endBeat, streamToWriter, thisCall, renderRangeBlock);
        // A call that renders nothing (the transport's position snapshot is not ahead of the end) still spends one
        // block of the budget, so a render that cannot advance ends at the cap instead of ticking forever.
        rangeBlocksRemaining_ -= juce::jmax(1, rendered);
    }

    rangeDone_ = cancelled_ || writeFailed_ || nextBlockBeat_ >= options_.endBeat || rangeBlocksRemaining_ <= 0;
    return rangeDone_;
}

// Plays up to maxBlocks of the pre-roll without writing them and returns how many it played. The block that ends on the
// wrap leaves the transport at the range's start; a looped pre-roll's loop is then turned off, so the first written
// block starts exactly there.
int StemSession::stepPreRoll(int maxBlocks) {
    const auto sink = [this](const juce::AudioBuffer<float>& block, const BlockTimeInfo& info) {
        if (info.bpm > 0.0)
            nextBlockBpm_ = info.bpm;
        nextBlockBeat_ = info.nextStartPpq >= 0.0 ? info.nextStartPpq : info.endPpq;
        preRollSamples_ += block.getNumSamples();
        if (!cancelled_ && progress_ && !progress_(progressFraction())) {
            cancelled_ = true;
            engine_.getTransport().stop();
        }
    };
    const auto gate = [this]() {
        if (cancelled_)
            return false;
        if (!engine_.getAudioClipStreamer().waitUntilPrimed(nextBlockBeat_, nextBlockBpm_, options_.sampleRate,
                                                            options_.blockSize, kPrimeTimeoutMs,
                                                            &engine_.getTransport().getTempoMap()))
            ++streamDropouts_;
        return true;
    };
    const int wanted = juce::jmin(maxBlocks, preRollBlocksRemaining_);
    const int rendered = wanted > 0 ? driver_->streamBlocks(wanted, sink, gate) : 0;
    preRollBlocksRemaining_ -= rendered;
    if (rendered < wanted)
        preRollBlocksRemaining_ = 0; // cancelled
    else if (preRollBlocksRemaining_ == 0 && loopedPreRoll())
        engine_.getTransport().setLoop(beforeLoopStartPpq_, beforeLoopEndPpq_, false);
    return rendered;
}

bool StemSession::stepTail(int maxBlocks) {
    if (isTailDone())
        return true;
    if (!isRangeDone())
        return false;

    const auto streamToWriter = [this](const juce::AudioBuffer<float>& block, const BlockTimeInfo& info) {
        if (info.bpm > 0.0)
            nextBlockBpm_ = info.bpm;
        nextBlockBeat_ = info.endPpq;

        if (cancelled_ || writeFailed_)
            return;

        if (!writeStems(block.getNumSamples())) {
            writeFailed_ = true;
            return;
        }

        if (progress_ && !progress_(progressFraction()))
            cancelled_ = true;
    };
    const auto renderTailBlock = [this]() { return !cancelled_ && !writeFailed_; };

    if (!tailSetupDone_) {
        tailSetupDone_ = true;
        fileLength_ = samplesWritten_ + (juce::int64)tailBlocksRemaining_ * options_.blockSize;
        tailBlocksRemaining_ += flushBlocks_;
        if (cancelled_ || writeFailed_)
            tailBlocksRemaining_ = 0;
        else if (tailBlocksRemaining_ > 0)
            engine_.getTransport().stop();
    }

    if (!cancelled_ && !writeFailed_ && tailBlocksRemaining_ > 0 && maxBlocks > 0) {
        const int thisCall = juce::jmin(maxBlocks, tailBlocksRemaining_);
        const int rendered = driver_->streamBlocks(thisCall, streamToWriter, renderTailBlock);
        tailBlocksRemaining_ -= rendered;
        if (rendered < thisCall)
            tailBlocksRemaining_ = 0;
    }

    tailDone_ = tailBlocksRemaining_ <= 0;
    return tailDone_;
}

StemResult StemSession::finish() {
    if (finished_)
        return finishedResult_;
    finished_ = true;

    if (setupFailed_) {
        finishedResult_ = setupResult_;
        return finishedResult_;
    }

    // Abandoned mid-render, same as BounceSession::finish().
    if (!rangeDone_ || !tailDone_)
        cancelled_ = true;

    // Flush and close every writer before any file is moved or inspected.
    for (auto& stem : stems_)
        stem.writer.reset();
    restoreTransportAndEngine();

    StemResult result;
    result.samplesWritten = samplesWritten_;
    result.streamDropouts = streamDropouts_;

    if (cancelled_) {
        // Every temp file dies with its `stems_` entry; no target was ever touched.
        result.message = "Stem export cancelled.";
        finishedResult_ = result;
        return finishedResult_;
    }

    if (writeFailed_) {
        result.message = "Failed while writing stems to \"" + destinationFolder_.getFullPathName() + "\".";
        finishedResult_ = result;
        return finishedResult_;
    }

    // Closing a writer is when an MP3 is actually encoded; it fails silently, so look at each file.
    for (auto& stem : stems_) {
        if (encodedOutputIsMissing(options_, stem.temporary->getFile())) {
            result.message = kMp3EncodeFailedMessage;
            finishedResult_ = result;
            return finishedResult_;
        }
    }

    // Move every stem into place only once every one of them rendered successfully - see the header
    // comment for why this cannot be perfectly atomic across N independent filesystem renames, and
    // why that residual gap does not matter for the property this export exists to guarantee.
    for (auto& stem : stems_) {
        if (!stem.temporary->overwriteTargetFileWithTemporary()) {
            result.message = "Could not move the rendered stems into \"" + destinationFolder_.getFullPathName() + "\".";
            finishedResult_ = result;
            return finishedResult_;
        }
        result.stemFiles.add(stem.finalFile);
        result.stemStrips.push_back(stem.nodeId);
    }

    if (progress_)
        progress_(1.0);

    result.ok = true;
    result.message = "Exported " + juce::String(stems_.size()) + " stem(s) (" + juce::String(samplesWritten_) +
                     " samples each) to \"" + destinationFolder_.getFileName() + "\".";
    if (streamDropouts_ > 0)
        result.message +=
            " " + juce::String(streamDropouts_) + " block(s) played silence while waiting for audio clips.";
    finishedResult_ = result;
    return finishedResult_;
}

double StemSession::progressFraction() const noexcept {
    return expectedTotalSamples_ > 0
               ? juce::jmin(1.0, (double)(samplesWritten_ + preRollSamples_) / (double)expectedTotalSamples_)
               : 1.0;
}

double StemSession::getProgress() const noexcept { return expectedTotalSamples_ > 0 ? progressFraction() : 0.0; }

} // namespace synth
