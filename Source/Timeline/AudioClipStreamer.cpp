#include "AudioClipStreamer.h"

#include "Timeline/AudioClipWarp.h"
#include "Timeline/ClipResample.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace synth {

namespace {

// Bounds pumpForTest()'s loop. One slice moves at most kFillChunkFrames per stream, so a fully
// caught-up pool needs ~(kPrefetchAheadFrames / kFillChunkFrames) slices; this is orders of
// magnitude above that and exists only so a bug cannot hang a test forever.
constexpr int kMaxPumpSlices = 100000;

// Extra file frames a resampling read needs beyond k * ratio: one before and two after the span
// the 4-point interpolator touches, plus one for the span's own rounding.
constexpr int kInterpolationPadding = 8;

} // namespace

//==============================================================================
AudioClipStreamer::AudioClipStreamer() {
    formatManager_.registerBasicFormats();
    // Sized once, here: the fill path must not allocate, and every stream shares this scratch
    // because only one stream is ever being filled at a time (the prefetch thread is single).
    // Wide enough for the largest resampling read: a chunk of playback frames at kMaxRatio file
    // frames each, plus the interpolator's 4-point support.
    fillScratch_.setSize(kNumChannels, kFillChunkFrames * kMaxRatio + kInterpolationPadding);
}

AudioClipStreamer::~AudioClipStreamer() { releaseAll(); }

//==============================================================================
// Message thread
//==============================================================================

void AudioClipStreamer::setAssetRoots(const juce::File& bundleRoot, const juce::File& recordingsRoot) {
    bundleRoot_ = bundleRoot;
    recordingsRoot_ = recordingsRoot;
}

juce::File AudioClipStreamer::getBundleRoot() const { return bundleRoot_; }

juce::File AudioClipStreamer::resolveAssetRef(const juce::String& ref) const {
    if (ref.isEmpty())
        return {};

    // The SAME predicate the document itself gates on (TimelineDoc::setClipAsset and fromVar both
    // use it): relative only, no `..` segment, no leading separator, no drive letter. Re-checked
    // here rather than trusted because this is the layer that actually opens a file — a ref can
    // reach a snapshot from a hand-edited bundle, and "the doc validated it" is not a property this
    // class should have to assume.
    if (!TimelineDoc::isValidAssetRef(ref))
        return {};

    juce::File root;
    juce::File resolved;

    if (ref.startsWith(kRecordingsRefPrefix)) {
        // The unsaved-project case: the ref INCLUDES the "Recordings/" segment and is resolved
        // against the directory that CONTAINS the Recordings folder — i.e. exactly the path
        // MainComponent::chooseTakeFiles built it from (`<app data>/<settings folder>` +
        // "Recordings/take-n.wav"). Containment is then checked against the Recordings folder
        // itself, which is tighter than the directory the ref was resolved against.
        if (recordingsRoot_ == juce::File())
            return {};
        root = recordingsRoot_;
        resolved = recordingsRoot_.getParentDirectory().getChildFile(ref);
    } else {
        if (bundleRoot_ == juce::File())
            return {};
        root = bundleRoot_;
        resolved = bundleRoot_.getChildFile(ref);
    }

    // Belt and braces over isValidAssetRef: whatever getChildFile made of the ref must still sit
    // UNDER its root. A ref that escapes is refused outright — this service never opens a file
    // outside the roots it was given, which is the whole point of storing refs relative in the
    // first place (see synth::ProjectBundle's asset policy).
    if (!resolved.isAChildOf(root))
        return {};

    if (!resolved.existsAsFile())
        return {};

    return resolved;
}

void AudioClipStreamer::syncToSnapshot(const TimelineSnapshot& snapshot) {
    // 1. What the document wants streamed, in DOCUMENT ORDER (track order, then clip start order —
    //    the snapshot's own run order). Refs that are empty, malformed, escaping or missing are
    //    skipped entirely: they render silence anyway, and skipping them here keeps them from
    //    burning a pool slot a playable clip could have used.
    std::vector<Assignment> desired;
    desired.reserve((std::size_t)kMaxStreams);

    for (const auto& track : snapshot.tracks) {
        if (track.kind != static_cast<int>(TrackKind::Audio))
            continue;

        const int first = track.firstAudioClip;
        const int last = track.firstAudioClip + track.numAudioClips;
        for (int i = first; i < last && i < (int)snapshot.audioClips.size(); ++i) {
            const auto& clip = snapshot.audioClips[(std::size_t)i];
            if (clip.clipId == kNoClip || clip.assetRef[0] == '\0')
                continue;

            const auto file = resolveAssetRef(juce::String::fromUTF8(clip.assetRef));
            if (file == juce::File())
                continue;

            desired.push_back({clip.clipId, file, assetKeyOf(clip.assetRef), clip.sourceStartSeconds, clip.startBeat,
                               clip.lengthBeats, clip.sourceBpm, clip.pitchSemitones});
        }
    }

    const juce::ScopedLock lock(assignmentLock_);

    std::array<Assignment, kMaxStreams> next{};
    std::vector<bool> placed(desired.size(), false);

    // 2. KEEP: a slot whose clip is still wanted, with the same file, stays exactly where it is —
    //    its reader stays open and its ring stays filled, so editing one clip never re-seeks the
    //    other thirty-one.
    for (int slot = 0; slot < kMaxStreams; ++slot) {
        const auto& current = assignments_[(std::size_t)slot];
        if (current.clipId == kNoClip)
            continue;

        for (std::size_t d = 0; d < desired.size(); ++d) {
            if (placed[d] || desired[d].clipId != current.clipId)
                continue;
            if (desired[d].file == current.file) {
                next[(std::size_t)slot] = desired[d]; // keeps the slot; refreshes the trim seed
                placed[d] = true;
            }
            break; // clip ids are unique doc-wide: there is no second entry to look at
        }
    }

    // 3. FILL: whatever is left goes into free slots in document order, until the pool runs out.
    //    Clips past the cap get no stream and are silent — see the class comment's policy note.
    //    A slot vacated lately is taken last: the audio thread may still be fading out of it.
    const std::uint32_t now = juce::Time::getMillisecondCounter();
    for (int slot = 0; slot < kMaxStreams; ++slot)
        if (assignments_[(std::size_t)slot].clipId != kNoClip && next[(std::size_t)slot].clipId == kNoClip)
            vacatedAtMs_[(std::size_t)slot] = now | 1u;

    for (std::size_t d = 0; d < desired.size(); ++d) {
        if (placed[d])
            continue;
        const int slot = freeSlotFor(next, now);
        if (slot < 0)
            break;
        next[(std::size_t)slot] = desired[d];
        vacatedAtMs_[(std::size_t)slot] = 0;
    }

    assignments_ = next;
    assignmentsDirty_.store(true, std::memory_order_release);

    startPrefetchThreadIfNeeded();
}

// A free slot nobody vacated within kLingerMs, else the one vacated longest ago; -1 with the pool full.
int AudioClipStreamer::freeSlotFor(const std::array<Assignment, kMaxStreams>& next, std::uint32_t now) const {
    int oldest = -1;
    for (int slot = 0; slot < kMaxStreams; ++slot) {
        if (next[(std::size_t)slot].clipId != kNoClip)
            continue;
        const auto vacated = vacatedAtMs_[(std::size_t)slot];
        if (vacated == 0 || now - vacated >= kLingerMs)
            return slot;
        if (oldest < 0 || now - vacated > now - vacatedAtMs_[(std::size_t)oldest])
            oldest = slot;
    }
    return oldest;
}

void AudioClipStreamer::releaseAll() {
    // Stop the prefetch thread FIRST. It is the only owner of every reader, so once it is gone this
    // thread may free them — which is why there is no retire list here: no reader is ever visible
    // to two threads at once.
    prefetchThread_.removeTimeSliceClient(&prefetchClient_);
    prefetchThread_.stopThread(4000);

    {
        const juce::ScopedLock lock(assignmentLock_);
        for (auto& assignment : assignments_)
            assignment = {};
        assignmentsDirty_.store(false, std::memory_order_release);
    }

    for (auto& stream : streams_)
        retireStream(stream);
}

void AudioClipStreamer::invalidateAllStreams() {
    // Release-paired with runOneSlice()'s acquire-check below and readFrames()'s acquire-load: by
    // the time either sees this true, this store has already happened.
    forceInvalidate_.store(true, std::memory_order_release);

    // Wake the prefetch thread immediately rather than let it discover the flag on its next
    // scheduled nap (up to 5 ms — see PrefetchClient::useTimeSlice). A no-op if it isn't running
    // (paused for a test, or nothing has ever synced a snapshot) — pumpForTest()/the next real slice
    // picks the flag up regardless.
    if (!prefetchPaused_.load(std::memory_order_relaxed))
        prefetchThread_.moveToFrontOfQueue(&prefetchClient_);
}

// Called from AudioEngine::handleStreamFormatChange in place of a bare invalidateAllStreams(): the
// rings are in engine-rate frames, so a rate change remaps every window and every file's ratio.
void AudioClipStreamer::setEngineSampleRate(double rate) {
    // Stored BEFORE the invalidate flag is raised (release), so the prefetch slice that consumes the
    // flag is guaranteed to see the new rate when it recomputes each stream's ratio.
    engineSampleRate_.store(rate > 0.0 ? rate : 0.0, std::memory_order_release);
    invalidateAllStreams();
}

double AudioClipStreamer::readFileSampleRate(const juce::File& file) {
    // A throwaway manager: formatManager_ belongs to the prefetch thread's reader creation.
    juce::AudioFormatManager manager;
    manager.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader(manager.createReaderFor(file));
    return reader != nullptr ? reader->sampleRate : 0.0;
}

double AudioClipStreamer::readFileSeconds(const juce::File& file) {
    juce::AudioFormatManager manager;
    manager.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader(manager.createReaderFor(file));
    return reader != nullptr && reader->sampleRate > 0.0 ? (double)reader->lengthInSamples / reader->sampleRate : 0.0;
}

void AudioClipStreamer::startPrefetchThreadIfNeeded() {
    if (prefetchPaused_.load(std::memory_order_relaxed))
        return;

    if (!prefetchThread_.isThreadRunning())
        prefetchThread_.startThread();
    prefetchThread_.addTimeSliceClient(&prefetchClient_); // addIfNotAlreadyThere — idempotent
}

void AudioClipStreamer::setPrefetchPausedForTest(bool paused) {
    prefetchPaused_.store(paused, std::memory_order_relaxed);
    if (paused) {
        prefetchThread_.removeTimeSliceClient(&prefetchClient_);
        prefetchThread_.stopThread(4000);
    } else {
        startPrefetchThreadIfNeeded();
    }
}

int AudioClipStreamer::pumpForTest() {
    int slices = 0;
    while (slices < kMaxPumpSlices && runOneSlice())
        ++slices;
    return slices;
}

//==============================================================================
// Offline render (message thread, blocking)
//==============================================================================

AudioClipStreamer::PrimeTargets AudioClipStreamer::primeTargetsForBeat(double beat, double bpm, double sampleRate,
                                                                       int framesAhead, const TempoMapData* map) const {
    PrimeTargets targets{};

    const juce::ScopedLock lock(assignmentLock_);
    for (int slot = 0; slot < kMaxStreams; ++slot) {
        const auto& assignment = assignments_[(std::size_t)slot];
        if (assignment.clipId == kNoClip)
            continue;

        // Clamped into the clip's own span: a clip that has not started yet is primed at its trim
        // point (which is where playback WILL enter it), not at a frame before the file begins.
        const double clipEnd = assignment.startBeat + juce::jmax(0.0, assignment.lengthBeats);
        const double clipBeat = juce::jlimit(assignment.startBeat, juce::jmax(assignment.startBeat, clipEnd), beat);

        targets[(std::size_t)slot] = {
            assignment.clipId,
            sourceFrameForClipBeat(assignment.startBeat, assignment.sourceStartSeconds, assignment.sourceBpm, clipBeat,
                                   bpm, sampleRate, map),
            warpedFramesAhead(assignment.sourceBpm, assignment.pitchSemitones != 0.0, bpm, sampleRate, framesAhead),
            assignment.pitchSemitones != 0.0};
    }

    return targets;
}

void AudioClipStreamer::publishWantedFrames(const PrimeTargets& targets) {
    for (int slot = 0; slot < kMaxStreams; ++slot) {
        const auto& target = targets[(std::size_t)slot];
        auto& handle = streams_[(std::size_t)slot].handle;
        if (target.clipId != kNoClip && handle.clipId.load(std::memory_order_acquire) == target.clipId)
            handle.wantedFrame.store(target.frame, std::memory_order_release);
    }
}

bool AudioClipStreamer::isPrimed(const PrimeTargets& targets) const {
    // Nothing is readable at all while a format change is in flight — readFrames() forces silence
    // until the prefetch thread has collapsed every window. See invalidateAllStreams().
    if (forceInvalidate_.load(std::memory_order_acquire))
        return false;

    for (int slot = 0; slot < kMaxStreams; ++slot) {
        const auto& target = targets[(std::size_t)slot];
        if (target.clipId == kNoClip)
            continue;

        const auto& handle = streams_[(std::size_t)slot].handle;
        if (handle.clipId.load(std::memory_order_acquire) != target.clipId)
            return false; // the prefetch thread has not applied this assignment yet

        if (!handle.ready.load(std::memory_order_acquire))
            continue; // assigned but unplayable: silence by design, never something to wait for

        const std::int64_t fileLength = handle.playbackLengthFrames.load(std::memory_order_acquire);
        if (fileLength <= 0 || target.frame >= fileLength)
            continue; // past the end of the take — silence is the correct content

        // A pitched clip with no stretch yet would be rendered at its recorded pitch.
        if (target.pitched) {
            const auto* warp = streams_[(std::size_t)slot].warpPtr.load(std::memory_order_acquire);
            if (warp == nullptr || !(warp->preparedSampleRate() > 0.0))
                return false;
        }

        const std::int64_t need = std::min(target.frame + target.framesAhead, fileLength);
        if (handle.ringStartSourceFrame.load(std::memory_order_acquire) > target.frame)
            return false;
        if (handle.ringEndSourceFrame.load(std::memory_order_acquire) < need)
            return false;
    }

    return true;
}

bool AudioClipStreamer::waitUntilPrimed(double beat, double bpm, double sampleRate, int framesAhead, int timeoutMs,
                                        const TempoMapData* map) {
    if (!(sampleRate > 0.0))
        return true;

    const int ahead = juce::jmax(0, framesAhead);
    const auto targets = primeTargetsForBeat(beat, bpm, sampleRate, ahead, map);

    // Steer BEFORE checking: the prefetch thread cannot reposition a ring it has not been told
    // about, and the very first block of an offline render is exactly the case where it has not.
    publishWantedFrames(targets);

    if (prefetchPaused_.load(std::memory_order_relaxed)) {
        // Paused means this thread is the only filler there is — the same synchronous pump tests
        // drive the service with, so an offline render never waits on a thread that cannot run.
        pumpForTest();
        return isPrimed(targets);
    }

    startPrefetchThreadIfNeeded();

    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32)juce::jmax(0, timeoutMs);
    for (;;) {
        if (isPrimed(targets))
            return true;

        prefetchThread_.moveToFrontOfQueue(&prefetchClient_);

        const auto now = juce::Time::getMillisecondCounter();
        if (now >= deadline)
            return isPrimed(targets);

        sliceCompleted_.wait((int)juce::jmin<juce::uint32>(5, deadline - now));
    }
}

//==============================================================================
// Audio thread
//==============================================================================

const AudioClipStreamer::StreamHandle* AudioClipStreamer::acquire(std::int64_t clipId) const noexcept {
    if (clipId == kNoClip)
        return nullptr;

    for (const auto& stream : streams_)
        if (stream.handle.clipId.load(std::memory_order_acquire) == clipId)
            return &stream.handle;

    return nullptr;
}

const AudioClipStreamer::StreamHandle* AudioClipStreamer::acquire(std::int64_t clipId,
                                                                  std::uint64_t assetKey) const noexcept {
    if (clipId == kNoClip)
        return nullptr;

    for (const auto& stream : streams_)
        if (stream.handle.clipId.load(std::memory_order_acquire) == clipId &&
            stream.handle.assetKey.load(std::memory_order_acquire) == assetKey)
            return &stream.handle;

    return nullptr;
}

// FNV-1a over the reference's bytes.
std::uint64_t AudioClipStreamer::assetKeyOf(const char* assetRef) noexcept {
    std::uint64_t key = 14695981039346656037ull;
    for (const char* c = assetRef; c != nullptr && *c != '\0'; ++c)
        key = (key ^ (std::uint64_t)(unsigned char)*c) * 1099511628211ull;
    return key != 0 ? key : 1;
}

// The key is checked again after the copy: a slot reused for other audio in between must not be heard.
int AudioClipStreamer::readHeld(const StreamHandle* handle, std::uint64_t assetKey, std::int64_t sourceFrame,
                                float* left, float* right, int numFrames) const noexcept {
    if (numFrames <= 0)
        return 0;
    if (handle == nullptr || handle->assetKey.load(std::memory_order_acquire) != assetKey) {
        zeroFrames(left, right, numFrames);
        return 0;
    }
    const int copied = copyFromWindow(*handle, sourceFrame, left, right, numFrames).copied;
    if (handle->assetKey.load(std::memory_order_acquire) != assetKey) {
        zeroFrames(left, right, numFrames);
        return 0;
    }
    return copied;
}

int AudioClipStreamer::readFrames(const StreamHandle* handle, std::int64_t sourceFrame, float* left, float* right,
                                  int numFrames) const noexcept {
    if (numFrames <= 0)
        return 0;

    if (handle == nullptr || left == nullptr || right == nullptr) {
        zeroFrames(left, right, numFrames);
        return 0;
    }

    // The steering signal, published unconditionally — even on a miss, because a miss is precisely
    // when the prefetch thread most needs to know where playback went.
    handle->wantedFrame.store(sourceFrame, std::memory_order_release);

    return copyFromWindow(*handle, sourceFrame, left, right, numFrames).copied;
}

void AudioClipStreamer::zeroFrames(float* left, float* right, int numFrames) noexcept {
    if (left != nullptr)
        std::memset(left, 0, sizeof(float) * (std::size_t)numFrames);
    if (right != nullptr)
        std::memset(right, 0, sizeof(float) * (std::size_t)numFrames);
}

AudioClipStreamer::WindowCopy AudioClipStreamer::copyFromWindow(const StreamHandle& handle, std::int64_t sourceFrame,
                                                                float* left, float* right,
                                                                int numFrames) const noexcept {
    const auto zeroAll = [&] {
        zeroFrames(left, right, numFrames);
        return WindowCopy{};
    };

    // A format change is in flight. Force silence rather than risk a coincidental hit on ring
    // content filled under the OLD sample-rate-to-source-frame mapping — see invalidateAllStreams().
    // This is checked BEFORE the window, so it holds even in the gap before the prefetch thread has
    // had a chance to collapse anything.
    if (forceInvalidate_.load(std::memory_order_acquire))
        return zeroAll();

    float* ring = handle.ringData.load(std::memory_order_acquire);
    if (ring == nullptr || !handle.ready.load(std::memory_order_acquire))
        return zeroAll();

    const std::int64_t end0 = handle.ringEndSourceFrame.load(std::memory_order_acquire);
    const std::int64_t start0 = handle.ringStartSourceFrame.load(std::memory_order_acquire);

    // What the ring can serve of [sourceFrame, sourceFrame + numFrames): clipped to the published
    // window AND to the last kRingFrames frames (a slot older than that has been reused).
    const std::int64_t lo = std::max(sourceFrame, std::max(start0, end0 - (std::int64_t)kRingFrames));
    const std::int64_t hi = std::min(sourceFrame + (std::int64_t)numFrames, end0);
    if (hi <= lo)
        return zeroAll();

    const int destOffset = (int)(lo - sourceFrame);
    const int count = (int)(hi - lo);

    if (destOffset > 0) {
        std::memset(left, 0, sizeof(float) * (std::size_t)destOffset);
        std::memset(right, 0, sizeof(float) * (std::size_t)destOffset);
    }
    const int tail = numFrames - destOffset - count;
    if (tail > 0) {
        std::memset(left + destOffset + count, 0, sizeof(float) * (std::size_t)tail);
        std::memset(right + destOffset + count, 0, sizeof(float) * (std::size_t)tail);
    }

    for (int i = 0; i < count; ++i) {
        const std::size_t slot = (std::size_t)((lo + i) & (std::int64_t)(kRingFrames - 1)) * (std::size_t)kNumChannels;
        left[destOffset + i] = ring[slot];
        right[destOffset + i] = ring[slot + 1];
    }

    // Re-check the window AFTER copying. The prefetch thread cannot structurally clobber anything at
    // or after `wantedFrame` (it never fills past wanted + 3/4 ring), but a reposition can retire
    // the whole window mid-copy, and this is what turns "should not happen" into "cannot be heard":
    // if the window moved off what we just read, the block is SILENCE rather than a mix of two
    // positions.
    const std::int64_t start1 = handle.ringStartSourceFrame.load(std::memory_order_acquire);
    const std::int64_t end1 = handle.ringEndSourceFrame.load(std::memory_order_acquire);
    if (start1 > lo || end1 - (std::int64_t)kRingFrames > lo || end1 < hi)
        return zeroAll();

    return {count, destOffset};
}

//==============================================================================
// Introspection
//==============================================================================

int AudioClipStreamer::indexOfClip(std::int64_t clipId) const noexcept {
    if (clipId == kNoClip)
        return -1;
    for (int i = 0; i < kMaxStreams; ++i)
        if (streams_[(std::size_t)i].handle.clipId.load(std::memory_order_acquire) == clipId)
            return i;
    return -1;
}

int AudioClipStreamer::getActiveStreamCount() const noexcept {
    int count = 0;
    for (const auto& stream : streams_)
        if (stream.handle.clipId.load(std::memory_order_acquire) != kNoClip)
            ++count;
    return count;
}

bool AudioClipStreamer::isClipReady(std::int64_t clipId) const noexcept {
    const int index = indexOfClip(clipId);
    return index >= 0 && streams_[(std::size_t)index].handle.ready.load(std::memory_order_acquire);
}

int AudioClipStreamer::getResidentFramesForClip(std::int64_t clipId) const noexcept {
    const int index = indexOfClip(clipId);
    if (index < 0)
        return 0;
    return streams_[(std::size_t)index].handle.ringData.load(std::memory_order_acquire) != nullptr ? kRingFrames : 0;
}

std::size_t AudioClipStreamer::getTotalResidentBytes() const noexcept {
    std::size_t total = 0;
    for (const auto& stream : streams_)
        if (stream.handle.ringData.load(std::memory_order_acquire) != nullptr)
            total += (std::size_t)kRingFrames * (std::size_t)kNumChannels * sizeof(float);
    return total;
}

//==============================================================================
// Prefetch thread
//==============================================================================

int AudioClipStreamer::PrefetchClient::useTimeSlice() {
    // Straight back for more while there is filling to do; a 5 ms nap when every ring is topped up.
    // Both numbers are latency-of-prefetch, never latency-of-audio — the audio thread never waits.
    return owner.runOneSlice() ? 0 : 5;
}

bool AudioClipStreamer::runOneSlice() {
    applyPendingAssignments();

    // Collapse every open stream's window to wherever it was last asked to read (its
    // wantedFrame — the steering signal readFrames() publishes on every call, hit or miss), THEN
    // clear the flag. Ordering matters: the flag must not be cleared (and readFrames()'s silence
    // gate lifted) until every stream has actually been collapsed, or a stream that hasn't been
    // serviced yet this pass could still be read against its stale, pre-invalidate window.
    if (forceInvalidate_.load(std::memory_order_acquire)) {
        for (auto& stream : streams_)
            if (stream.reader != nullptr) {
                // The engine rate may have changed: remap the stream's ratio and length FIRST, so the
                // refill that follows the collapse is already at the new mapping.
                applyRateMapping(stream);
                prepareWarp(stream);
                collapseWindow(stream, stream.handle.wantedFrame.load(std::memory_order_acquire));
            }
        forceInvalidate_.store(false, std::memory_order_release);
    }

    bool didWork = false;
    for (auto& stream : streams_)
        didWork = serviceStream(stream) || didWork;

    // Whatever this pass achieved is visible now: wake anyone blocked in waitUntilPrimed() rather
    // than make an offline render discover it on a polling interval.
    sliceCompleted_.signal();

    return didWork;
}

void AudioClipStreamer::applyPendingAssignments() {
    if (!assignmentsDirty_.exchange(false, std::memory_order_acq_rel))
        return;

    // Copied out under the lock, then acted on outside it: opening a file must never happen with a
    // lock the message thread also takes.
    std::array<Assignment, kMaxStreams> wanted{};
    {
        const juce::ScopedLock lock(assignmentLock_);
        wanted = assignments_;
    }

    for (int slot = 0; slot < kMaxStreams; ++slot) {
        auto& stream = streams_[(std::size_t)slot];
        const auto& want = wanted[(std::size_t)slot];

        // A dropped clip with nothing to take its place keeps its stream a little, for the fade-out.
        if (want.clipId == kNoClip && stream.assignedClipId != kNoClip && stream.reader != nullptr) {
            lingerStream(stream);
            continue;
        }
        if (want.clipId != kNoClip || !stream.lingering)
            stream.warpWanted = want.sourceBpm > 0.0 || want.pitchSemitones != 0.0;
        if (want.clipId == stream.assignedClipId && want.file == stream.assignedFile)
            continue;

        retireStream(stream);
        if (want.clipId != kNoClip)
            openStream(stream, want);
    }
}

// Un-published like a retired slot, so nothing new finds it; the reader, window and asset key stay for a holder.
void AudioClipStreamer::lingerStream(ClipStream& stream) {
    stream.handle.clipId.store(kNoClip, std::memory_order_release);
    stream.assignedClipId = kNoClip;
    stream.assignedFile = juce::File();
    stream.lingering = true;
    stream.lingerStartMs = juce::Time::getMillisecondCounter();
}

void AudioClipStreamer::retireStream(ClipStream& stream) {
    // Un-publish FIRST: the audio thread finds a slot by its clip id, so clearing that is what makes
    // the slot invisible before anything it points at is torn down.
    stream.handle.clipId.store(kNoClip, std::memory_order_release);
    stream.handle.assetKey.store(0, std::memory_order_release);
    stream.handle.ready.store(false, std::memory_order_release);
    stream.lingering = false;
    stream.handle.fileSampleRate.store(0.0, std::memory_order_release);
    stream.handle.playbackLengthFrames.store(0, std::memory_order_release);
    collapseWindow(stream, 0);

    // The reader is prefetch-thread-owned, so destroying it here needs no hand-off. (releaseAll()
    // is the one message-thread caller, and it stops the prefetch thread before calling this.)
    stream.reader.reset();
    stream.assignedClipId = kNoClip;
    stream.assignedFile = juce::File();
    stream.fileLengthFrames = 0;
    stream.playbackLengthFrames = 0;
    // ringStorage_ is deliberately NOT freed: a slot keeps its ring for the process' lifetime, so
    // handle.ringData is stable the moment it is first published and the audio thread never sees it
    // change under a live clip id.
}

void AudioClipStreamer::openStream(ClipStream& stream, const Assignment& assignment) {
    const std::int64_t clipId = assignment.clipId;
    stream.assignedClipId = clipId;
    stream.assignedFile = assignment.file;

    stream.reader.reset(formatManager_.createReaderFor(assignment.file));

    if (stream.reader == nullptr || stream.reader->numChannels == 0 || stream.reader->lengthInSamples <= 0) {
        // Assigned but unplayable (deleted between resolve and open, unsupported format, empty).
        // The slot still carries the clip id so introspection can tell "no stream" from "a stream
        // that cannot play", and `ready` stays false, so the audio thread gets silence either way.
        stream.reader.reset();
        stream.fileLengthFrames = 0;
        stream.handle.assetKey.store(assignment.assetKey, std::memory_order_release);
        stream.handle.clipId.store(clipId, std::memory_order_release);
        return;
    }

    stream.fileLengthFrames = stream.reader->lengthInSamples;
    applyRateMapping(stream);

    // Allocate this slot's ring on FIRST use only, and never free or move it afterwards — that is
    // what makes the pointer safe to publish once and read forever. An engine whose session has no
    // audio clips therefore costs no ring memory at all.
    if (stream.ringStorage == nullptr) {
        stream.ringStorage = std::make_unique<float[]>((std::size_t)kRingFrames * (std::size_t)kNumChannels);
        std::memset(stream.ringStorage.get(), 0, sizeof(float) * (std::size_t)kRingFrames * (std::size_t)kNumChannels);
        stream.handle.ringData.store(stream.ringStorage.get(), std::memory_order_release);
    }

    // Start empty at the clip's own trim point, so the very first fill covers what playback will
    // actually ask for rather than the head of the file (see Assignment::sourceStartSeconds).
    // The seed is a PLAYBACK frame: the trim in seconds at the engine rate, or at the file's own rate
    // while the engine rate is unknown (the ratio is then 1, so the two agree).
    const double engineRate = engineSampleRate_.load(std::memory_order_acquire);
    const double rate = engineRate > 0.0 ? engineRate : juce::jmax(0.0, stream.reader->sampleRate);
    const std::int64_t seed = (std::int64_t)std::llround(
        juce::jlimit(0.0, (double)stream.playbackLengthFrames, assignment.sourceStartSeconds * rate));
    collapseWindow(stream, seed);
    stream.handle.wantedFrame.store(seed, std::memory_order_release);
    stream.handle.fileSampleRate.store(stream.reader->sampleRate, std::memory_order_release);
    stream.handle.ready.store(true, std::memory_order_release);

    stream.handle.assetKey.store(assignment.assetKey, std::memory_order_release);

    // Published LAST: this release store is what makes everything above visible to the audio
    // thread's acquire-load in acquire().
    stream.handle.clipId.store(clipId, std::memory_order_release);
}

void AudioClipStreamer::applyRateMapping(ClipStream& stream) {
    const double engineRate = engineSampleRate_.load(std::memory_order_acquire);
    const double fileRate = stream.reader != nullptr ? stream.reader->sampleRate : 0.0;

    double ratio = 1.0;
    if (engineRate > 0.0 && fileRate > 0.0) {
        ratio = juce::jlimit(1.0 / kMaxRatio, (double)kMaxRatio, fileRate / engineRate);
        if (std::abs(ratio - 1.0) < 1.0e-9)
            ratio = 1.0; // exactly equal rates keep the bit-exact copy path
    }

    stream.ratio = ratio;
    stream.playbackLengthFrames =
        ratio == 1.0 ? stream.fileLengthFrames : (std::int64_t)std::ceil((double)stream.fileLengthFrames / ratio);
    stream.handle.playbackLengthFrames.store(stream.playbackLengthFrames, std::memory_order_release);
}

void AudioClipStreamer::collapseWindow(ClipStream& stream, std::int64_t frame) {
    // END first: readability is gated on the end, so storing it collapses the window to empty
    // before the start moves — the audio thread can never observe a start past a stale end and
    // conclude that old bytes are valid.
    stream.windowEnd = frame;
    stream.handle.ringEndSourceFrame.store(frame, std::memory_order_release);
    stream.windowStart = frame;
    stream.handle.ringStartSourceFrame.store(frame, std::memory_order_release);
}

bool AudioClipStreamer::serviceStream(ClipStream& stream) {
    if (stream.reader == nullptr)
        return false;
    if (stream.lingering) {
        // Not filled any more: the window already reaches far past the fade that reads it.
        if (juce::Time::getMillisecondCounter() - stream.lingerStartMs >= kLingerMs)
            retireStream(stream);
        return false;
    }
    prepareWarp(stream);

    std::int64_t wanted = stream.handle.wantedFrame.load(std::memory_order_acquire);
    if (wanted < 0)
        wanted = 0;

    // A gap or a seek: playback is somewhere this ring cannot serve, so throw the window away and
    // start again from there. `wanted > windowEnd` is a forward jump past what we have; `wanted <
    // windowStart` is a locate backwards (or a loop wrap), which the ring cannot rewind into.
    if (wanted < stream.windowStart || wanted > stream.windowEnd)
        collapseWindow(stream, wanted);

    if (stream.windowEnd >= stream.playbackLengthFrames)
        return false; // the whole rest of this file is silence; nothing left to fetch

    const std::int64_t target = wanted + (std::int64_t)kPrefetchAheadFrames;
    if (stream.windowEnd >= target)
        return false; // already a comfortable distance ahead of the playhead

    const std::int64_t roomToTarget = target - stream.windowEnd;
    const std::int64_t roomInFile = stream.playbackLengthFrames - stream.windowEnd;
    const int frames = (int)std::min<std::int64_t>(std::min(roomToTarget, roomInFile), kFillChunkFrames);
    if (frames <= 0)
        return false;

    float* ring = stream.handle.ringData.load(std::memory_order_relaxed);
    if (ring == nullptr)
        return false;

    // STEP 1 — shrink the window BEFORE overwriting a single slot, so a frame the audio thread may
    // still be reading is never clobbered while it is still advertised as valid. Because the fill
    // never goes past wanted + 3/4 ring, newStart can never reach `wanted`: the quarter-ring of
    // history behind the playhead is structurally safe (see the header's fill-ordering argument).
    const std::int64_t newStart =
        std::max(stream.windowStart, stream.windowEnd + (std::int64_t)frames - (std::int64_t)kRingFrames);
    if (newStart != stream.windowStart) {
        stream.windowStart = newStart;
        stream.handle.ringStartSourceFrame.store(newStart, std::memory_order_release);
    }

    // STEP 2 — read into the de-interleaving scratch and write the ring slots. At equal rates a
    // plain copy; otherwise resampled (which may shrink the chunk to fit the scratch).
    const int written = stream.ratio == 1.0 ? fillDirect(stream, ring, frames) : fillResampled(stream, ring, frames);

    // STEP 3 — mark the new frames valid LAST. Release-paired with the audio thread's acquire load,
    // so seeing the new end guarantees seeing the samples behind it.
    stream.windowEnd += written;
    stream.handle.ringEndSourceFrame.store(stream.windowEnd, std::memory_order_release);
    return true;
}

int AudioClipStreamer::fillDirect(ClipStream& stream, float* ring, int frames) {
    // Both channel flags true means: a MONO file is duplicated into both channels, a file with more
    // than two channels contributes its first two, and an integer format is converted to float — all
    // of it inside juce::AudioFormatReader.
    stream.reader->read(&fillScratch_, 0, frames, stream.windowEnd, true, true);

    const float* sourceLeft = fillScratch_.getReadPointer(0);
    const float* sourceRight = fillScratch_.getReadPointer(1);
    for (int i = 0; i < frames; ++i) {
        const std::size_t slot =
            (std::size_t)((stream.windowEnd + i) & (std::int64_t)(kRingFrames - 1)) * (std::size_t)kNumChannels;
        ring[slot] = sourceLeft[i];
        ring[slot + 1] = sourceRight[i];
    }
    return frames;
}

// Resampling: an imported 44.1 kHz file plays at its true pitch and length on a 48 kHz device. The
// ratio fileRate / engineRate is clamped to [1/kMaxRatio, kMaxRatio] (the fill scratch is sized for
// it); outside that the file still plays, at the wrong speed. Equal rates never come here.
int AudioClipStreamer::fillResampled(ClipStream& stream, float* ring, int frames) {
    // Playback frame n sits at file position p = n * ratio; its Hermite support is the file frames
    // floor(p) - 1 .. floor(p) + 2. For the playback frames [e, e + k) that is one contiguous file
    // span, read with ONE call (JUCE zero-fills positions before 0 and past the end, which is
    // exactly the silence the interpolator should see there).
    const double ratio = stream.ratio;
    const std::int64_t e = stream.windowEnd;
    const int scratchFrames = fillScratch_.getNumSamples();

    const auto spanFor = [&](int k) {
        return (std::int64_t)std::floor((double)(e + k - 1) * ratio) - (std::int64_t)std::floor((double)e * ratio) + 4;
    };
    int k = frames;
    while (k > 1 && spanFor(k) > scratchFrames)
        --k; // never binds for ratio <= kMaxRatio; a guard, not a path

    const std::int64_t start = (std::int64_t)std::floor((double)e * ratio) - 1;
    const int span = (int)spanFor(k);
    stream.reader->read(&fillScratch_, 0, span, start, true, true);

    const float* sourceLeft = fillScratch_.getReadPointer(0);
    const float* sourceRight = fillScratch_.getReadPointer(1);
    for (int i = 0; i < k; ++i) {
        const double position = (double)(e + i) * ratio;
        const double base = std::floor(position);
        const float frac = (float)(position - base);
        const int j = (int)((std::int64_t)base - start) - 1; // index of the frame before `base`

        const std::size_t slot = (std::size_t)((e + i) & (std::int64_t)(kRingFrames - 1)) * (std::size_t)kNumChannels;
        ring[slot] = hermite4(sourceLeft[j], sourceLeft[j + 1], sourceLeft[j + 2], sourceLeft[j + 3], frac);
        ring[slot + 1] = hermite4(sourceRight[j], sourceRight[j + 1], sourceRight[j + 2], sourceRight[j + 3], frac);
    }
    return k;
}

} // namespace synth
