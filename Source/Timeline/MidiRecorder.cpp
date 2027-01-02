#include "MidiRecorder.h"
#include "../AppUndoManager.h"
#include "AudioEngine/CanvasMidiSources.h"
#include "MidiTakeLog.h"
#include "Timeline/PunchReplace.h"
#include "Transport/TempoMap.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

namespace synth {

namespace {
// The last beat the block plays before it folds back to the loop start (its end when it does not wrap).
double furthestBeatBeforeWrap(const BlockTimeInfo& info) noexcept {
    return info.loopWrapSample >= 0 || info.wrapsAtBlockEnd ? info.loopEndPpq : info.endPpq;
}

// A sequencer's step starts on the first whole sample after its beat, so the beat read back from that sample is up to
// one sample off. Within that distance the note is put on the exact 1/960 beat it was meant for; without this a step
// on the punch-in could land just before it and be lost, and a last note could push the clip a beat longer.
double onTheGrid(double beat, double beatsPerSample) noexcept {
    constexpr double kTicksPerBeat = 960.0;
    const double nearest = std::round(beat * kTicksPerBeat) / kTicksPerBeat;
    return std::abs(beat - nearest) <= beatsPerSample * 1.01 ? nearest : beat;
}
} // namespace

// The take's event list lives behind a pointer so MidiRecorder.h, which the app's main header includes, stays free of
// the pairing types. drainLive() fills it while a take records (the live preview reads it, MidiRecorder::livePreview),
// and stopAndCommit() pairs the very same list, so what was drawn is what is committed.
MidiRecorder::MidiRecorder()
    : take_(std::make_unique<MidiTakeLog>())
    , punch_(std::make_unique<PunchWindow>()) {}

MidiRecorder::~MidiRecorder() = default;

bool MidiRecorder::captures(const BlockTimeInfo& info) const noexcept {
    return recording.load(std::memory_order_relaxed) && info.playing && info.beatsPerSample() > 0.0 && !movedAway(info);
}

void MidiRecorder::captureInputs(const juce::MidiBuffer& midi, const BlockTimeInfo& info,
                                 const SourcedNotes& sourced) noexcept {
    if (!captures(info))
        return;

    for (const auto metadata : midi) {
        // Filter on the raw byte count BEFORE touching the data as a message: building a
        // juce::MidiMessage heap-allocates for anything longer than its 8-byte inline buffer (SysEx,
        // MTC full frame), and this runs on the audio thread. Note on/off is always 3 bytes.
        if (metadata.numBytes != 3)
            continue;
        captureNote(kAnySource, metadata.data, metadata.samplePosition, info);
    }

    // The device-filtered targets read the per-device copy instead. The engine drains it once per device callback
    // and a sliced callback renders several passes, so each pass takes only the events inside its own slice.
    for (int i = 0; i < sourced.count; ++i) {
        const auto& event = sourced.events[i];
        const int position = event.samplePosition - sourced.offset;
        if (position >= 0 && position < sourced.length)
            captureNote(event.source, event.bytes, position, info);
    }
}

void MidiRecorder::captureCanvas(const CanvasMidiSources& canvas, const BlockTimeInfo& info) noexcept {
    if (!captures(info))
        return;
    canvas.forEachWithNotes([&](int source, const CanvasMidiLane& lane) {
        for (const auto& event : lane)
            captureNote(source, event.bytes, event.samplePosition, info, Timing::OnTheGrid);
        if (lane.overran() && hasTargetOn(source))
            overrunFlag.store(true, std::memory_order_relaxed);
    });
}

bool MidiRecorder::hasTargetOn(int source) const noexcept {
    const int count = targetCount_.load(std::memory_order_relaxed);
    return std::any_of(targetSources_.begin(), targetSources_.begin() + count,
                       [source](const auto& target) { return target.load(std::memory_order_relaxed) == source; });
}

void MidiRecorder::endBlock(const BlockTimeInfo& info) noexcept {
    if (!captures(info))
        return;
    // Latched once the block's notes are all in, so every one of them was held to the same rule.
    if (furthestBeatBeforeWrap(info) >= punchInBeat_.load(std::memory_order_relaxed))
        punchReached_.store(true, std::memory_order_relaxed);
    pushPosition(info);
    // Moved on only here, so all three calls of one block are held to the same expected start.
    if (endsAtJump_.load(std::memory_order_relaxed))
        nextBeat_.store(info.nextStartPpq, std::memory_order_relaxed);
}

// A punch recorded by playing ends where the playhead is moved: what is played after a jump belongs to another place in
// the song, and the message thread hears of the jump only at its next tick. The loop's own wrap is no jump, since the
// block before it already says where the next one starts.
bool MidiRecorder::movedAway(const BlockTimeInfo& info) const noexcept {
    constexpr double kJumpBeats = 1.0e-3;
    if (!endsAtJump_.load(std::memory_order_relaxed))
        return false;
    const double expected = nextBeat_.load(std::memory_order_relaxed);
    return expected >= 0.0 && std::abs(info.startPpq - expected) > kJumpBeats;
}

// One position event per block (target -1, no note): where the take is at the block's end and in which loop pass. It
// rides the same ring as the notes, so the message thread always sees it in order with them: a note still held ends
// there, and a note struck in an earlier pass ends at its own loop end (pairNotes). Then the pass count moves on for
// a block that wrapped, a wrap on the block's last sample included.
void MidiRecorder::pushPosition(const BlockTimeInfo& info) noexcept {
    const int pass = pass_.load(std::memory_order_relaxed);
    Event position;
    position.target = -1;
    position.loopEndBeat = info.looping ? info.loopEndPpq : 0.0;
    if (info.loopWrapSample >= 0) {
        position.beat =
            info.loopStartPpq + (double)(info.numSamples - info.loopWrapSample) * info.beatsPerSampleAfterWrap();
        position.pass = pass + 1;
    } else {
        position.beat = info.wrapsAtBlockEnd ? info.loopEndPpq : info.endPpq;
        position.pass = pass;
    }
    // Marks may take only the ring's first half, so a drain that falls behind (a busy message thread, a test that
    // never drains) can fill it with marks but never crowd out the notes. A dropped mark loses no note and raises no
    // overrun warning: the next block's mark replaces it.
    if (ring.getNumReady() < kRingCapacity / 2)
        juce::ignoreUnused(ring.push(position));
    if (info.loopWrapSample >= 0 || info.wrapsAtBlockEnd)
        pass_.store(pass + 1, std::memory_order_relaxed);
}

// Every target whose source and channel match gets its own copy of the note, so two targets on the same input (say
// one per channel) each record theirs.
void MidiRecorder::captureNote(int source, const std::uint8_t* bytes, int samplePosition, const BlockTimeInfo& info,
                               Timing timing) noexcept {
    const int status = bytes[0] & 0xf0;
    const bool isOn = status == 0x90 && bytes[2] > 0;
    const bool isOff = status == 0x80 || (status == 0x90 && bytes[2] == 0);
    if (!isOn && !isOff)
        return;

    const double beatsPerSample = info.beatsPerSample();
    double beat;
    const bool afterWrap = info.loopWrapSample >= 0 && samplePosition >= info.loopWrapSample;
    if (afterWrap)
        beat = info.loopStartPpq + (double)(samplePosition - info.loopWrapSample) * info.beatsPerSampleAfterWrap();
    else
        beat = info.startPpq + (double)samplePosition * beatsPerSample;
    if (timing == Timing::OnTheGrid) {
        const double exact = onTheGrid(beat, afterWrap ? info.beatsPerSampleAfterWrap() : beatsPerSample);
        // Never onto the loop's end: a beat there belongs to the next pass, which starts at the loop's start.
        if (!info.looping || beat >= info.loopEndPpq || exact < info.loopEndPpq || isOff)
            beat = exact;
    }
    // Pre-roll (a count-in's bars): heard, but never recorded. The punch only opens the take; a note before that beat
    // on a later loop pass, this block's own wrap included, was played after it.
    const double punchInBeat = punchInBeat_.load(std::memory_order_relaxed);
    if (beat < punchInBeat && !punchReached_.load(std::memory_order_relaxed) &&
        !(afterWrap && furthestBeatBeforeWrap(info) >= punchInBeat))
        return;

    Event event;
    event.beat = beat;
    event.pitch = bytes[1] & 0x7f;
    event.velocity = isOn ? (bytes[2] & 0x7f) : 0;
    event.channel = (bytes[0] & 0x0f) + 1;
    event.isNoteOn = isOn;
    event.loopEndBeat = info.looping ? info.loopEndPpq : 0.0; // where a note held across the wrap is closed
    event.pass = pass_.load(std::memory_order_relaxed) + (afterWrap ? 1 : 0);

    const int count = targetCount_.load(std::memory_order_relaxed);
    for (int t = 0; t < count; ++t) {
        if (targetSources_[(size_t)t].load(std::memory_order_relaxed) != source)
            continue;
        const int channel = targetChannels_[(size_t)t].load(std::memory_order_relaxed);
        if (channel != 0 && channel != event.channel)
            continue;
        event.target = t;
        pushEvent(event);
    }
}

void MidiRecorder::pushEvent(const Event& event) noexcept {
    // Full: drop rather than block the audio thread. Surfaced later via hadOverrun().
    if (!ring.push(event))
        overrunFlag.store(true, std::memory_order_relaxed);
}

void MidiRecorder::startRecording(TrackId armedTrackIn, double punchInBeatIn) {
    startRecording(std::vector<TakeTarget>{{armedTrackIn, kAnySource, 0}}, punchInBeatIn);
}

// `punch` is the range the take records into, its start no earlier than `punchInBeat`. The audio thread needs nothing
// beyond that start (captureBlock drops what is before it); the end is applied on the message thread, so the live
// preview and the commit cut at the same beat: notes struck at or after it are dropped, a held note ends there, and
// the committed clip is exactly the range, replacing what the track's clips held in it.
void MidiRecorder::startRecording(const std::vector<TakeTarget>& targets, double punchInBeatIn,
                                  const PunchWindow& punch) {
    startRecording(targets, punchInBeatIn);
    *punch_ = punch;
    endsAtJump_.store(punch.onlyPass >= 0, std::memory_order_relaxed);
}

void MidiRecorder::startRecording(const std::vector<TakeTarget>& targets, double punchInBeatIn) {
    *punch_ = {}; // no range unless the overload above sets one right after
    // Disarm first: guarantees no further audio-thread writes land in the ring while it's being
    // reset (captureBlock checks `recording` before touching the ring at all).
    recording.store(false, std::memory_order_relaxed);
    ring.reset();
    take_->clear();
    pass_.store(0, std::memory_order_relaxed);
    punchReached_.store(false, std::memory_order_relaxed);
    endsAtJump_.store(false, std::memory_order_relaxed);
    nextBeat_.store(-1.0, std::memory_order_relaxed);
    overrunFlag.store(false, std::memory_order_relaxed);
    const int count = std::min((int)targets.size(), kMaxTargets);
    for (int t = 0; t < count; ++t) {
        const auto& target = targets[(size_t)t];
        targetTracks_[(size_t)t] = target.track;
        targetSources_[(size_t)t].store(target.source, std::memory_order_relaxed);
        targetChannels_[(size_t)t].store(target.channel, std::memory_order_relaxed);
    }
    targetCount_.store(count, std::memory_order_relaxed);
    punchInBeat_.store(punchInBeatIn, std::memory_order_relaxed);
    recording.store(true, std::memory_order_relaxed);
}

// The ring's events join the take's list in the order they were played, position marks included (pushPosition).
void MidiRecorder::drainLive() {
    ring.drain([this](const Event& e) {
        take_->append({e.target, e.beat, e.loopEndBeat, e.pass, e.pitch, e.velocity, e.channel, e.isNoteOn});
    });
}

// One target's clip from the take so far: its notes paired (a still-held one closes at `stopAt`), cut to the punch
// range when there is one, and boxed as the clip. A punched take's clip is the range itself, from where it began to
// where it stopped (a take that stopped before the range's end leaves the rest of the range alone). False: nothing to
// commit.
bool MidiRecorder::clipForTarget(int target, const TakePosition& stopAt, TakeClip& out) const {
    const auto& events = take_->events();
    std::vector<MidiTakeEvent> own;
    std::copy_if(events.begin(), events.end(), std::back_inserter(own),
                 [target, last = punch_->onlyPass](const MidiTakeEvent& e) {
                     return e.target == target && (last < 0 || e.pass <= last);
                 });
    auto notes = pairNotes(own, stopAt, kMinNoteLengthBeats);
    if (punch_->active())
        clipNotesToPunch(notes, *punch_, kMinNoteLengthBeats);
    if (notes.empty())
        return false; // nothing captured for this target, only stray note-offs, or nothing inside the punch range
    if (!punch_->active()) {
        out = takeClip(targetTracks_[(size_t)target], std::move(notes), kMinNoteLengthBeats);
        return true;
    }
    // A take that looped round has played the whole range; one in its first pass ends where it stopped.
    const double takeEnd = stopAt.pass > std::max(0, punch_->onlyPass) ? punch_->endBeat : stopAt.beat;
    out = punchTakeClip(targetTracks_[(size_t)target], std::move(notes), *punch_, takeEnd, kMinNoteLengthBeats);
    return true;
}

// The same per-target pairing stopAndCommit runs, closed at the same latest position.
std::vector<TakeClip> MidiRecorder::livePreview() const {
    std::vector<TakeClip> clips;
    if (take_->events().empty())
        return clips;
    const int targetCount = targetCount_.load(std::memory_order_relaxed);
    for (int t = 0; t < targetCount; ++t) {
        TakeClip clip;
        if (!clipForTarget(t, take_->now(), clip))
            continue;
        clip.liveEnd = punch_->active() ? std::min(take_->now().beat, punch_->endBeat) : take_->now().beat;
        clips.push_back(std::move(clip)); // the preview's box follows the playhead; the commit rounds up
    }
    return clips;
}

bool MidiRecorder::stopAndCommit(TimelineDoc& doc, AppUndoManager& undo) {
    recording.store(false, std::memory_order_relaxed);

    // The rest of the ring joins the very list the live preview drew from. Message thread only.
    drainLive();
    const auto& events = take_->events();

    if (events.empty())
        return false;

    // A still-held note closes where the take is now (its last position mark), as the preview drew it.
    const TakePosition stopAt = take_->now();

    std::vector<TakeClip> clips;
    const int targetCount = targetCount_.load(std::memory_order_relaxed);
    for (int t = 0; t < targetCount; ++t) {
        TakeClip clip;
        if (clipForTarget(t, stopAt, clip))
            clips.push_back(std::move(clip));
    }
    if (clips.empty())
        return false;

    // Every target's clip in ONE undo step: one Record press is one thing to undo. A punched take first clears the
    // range on its track, cutting a clip that crosses an edge (its far part stays as it was).
    const auto punch = *punch_;
    return undo.recordTimelineChange(doc, [&] {
        for (const auto& recorded : clips) {
            if (punch.active())
                clearRangeForPunch(doc, recorded.track, recorded.start, recorded.start + recorded.length,
                                   punch.secondsPerBeat);
            const ClipId clip = doc.addClip(recorded.track, recorded.start, recorded.length, "Take");
            if (!clip.isValid())
                continue; // invalid track or the track is already at kMaxClipsPerTrack: nothing for it
            for (const auto& n : recorded.notes) {
                MidiNote note;
                note.startBeat = n.startBeat - recorded.start;
                note.lengthBeats = n.lengthBeats;
                note.pitch = n.pitch;
                note.velocity = n.velocity;
                note.channel = n.channel;
                doc.addNote(clip, note);
            }
        }
    });
}

} // namespace synth
