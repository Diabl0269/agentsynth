#include "TransportService.h"
#include "AudioEngine/SpscRing.h"
#include "Music/SongKey.h"

#include <algorithm>

namespace synth {

namespace {

// Whether both lists set the same time signatures on the same bars; tempo-only changes and ramps are ignored.
bool sameSignatures(const TempoChangeList& a, const TempoChangeList& b) noexcept {
    const auto next = [](const TempoChangeList& list, int from) {
        while (from < list.count && list.items[(std::size_t)from].numerator == 0)
            ++from;
        return from;
    };
    int i = next(a, 0), j = next(b, 0);
    for (; i < a.count && j < b.count; i = next(a, i + 1), j = next(b, j + 1)) {
        const auto& x = a.items[(std::size_t)i];
        const auto& y = b.items[(std::size_t)j];
        if (x.bar != y.bar || x.numerator != y.numerator || x.denominator != y.denominator)
            return false;
    }
    return i >= a.count && j >= b.count;
}

} // namespace

TransportService::TransportService()
    : commandRing(std::make_unique<SpscRing<Command>>(kFifoCapacity))
    , changeRing(std::make_unique<SpscRing<TempoChangeList>>(kChangeFifoCapacity)) {
    publishSnapshot();
}

TransportService::~TransportService() = default;

// -- Message-thread API -------------------------------------------------------

bool TransportService::play() {
    giveWay();
    Command c;
    c.type = Command::Type::Play;
    return postCommand(c);
}

bool TransportService::stop() {
    giveWay();
    Command c;
    c.type = Command::Type::Stop;
    return postCommand(c);
}

bool TransportService::locateBeat(double beat) {
    giveWay();
    Command c;
    c.type = Command::Type::LocateBeat;
    c.a = std::max(0.0, beat);
    return postCommand(c);
}

bool TransportService::setLoop(double startBeat, double endBeat, bool enabled) {
    giveWay();
    Command c;
    c.type = Command::Type::SetLoop;
    c.a = std::max(0.0, startBeat);
    c.b = std::max(0.0, endBeat);
    c.flag = enabled && (c.b - c.a >= kMinLoopLengthBeats);
    if (!postCommand(c))
        return false;
    documentState_.loopStartBeat = c.a;
    documentState_.loopEndBeat = c.b;
    documentState_.loopEnabled = c.flag;
    return true;
}

// A render's own loop command. The document keeps the user's loop meanwhile, so a save, a toggle or the Loop button
// during the render still sees it; restoreLoopAfterRender() sends the document's own again.
bool TransportService::disableLoopForRender() {
    Command c;
    c.type = Command::Type::SetLoop;
    c.a = documentState_.loopStartBeat;
    c.b = documentState_.loopEndBeat;
    return postCommand(c);
}

bool TransportService::restoreLoopAfterRender() {
    Command c;
    c.type = Command::Type::SetLoop;
    c.a = documentState_.loopStartBeat;
    c.b = documentState_.loopEndBeat;
    c.flag = documentState_.loopEnabled;
    return postCommand(c);
}

// Called through a copy: ending the render takes the hook away while it runs.
void TransportService::giveWay() {
    if (const auto hook = giveWay_)
        hook();
}

// Message thread only, and nothing is posted: no audio-thread code reads the punch range. A take freezes it when
// Record is pressed (MainComponent::handleRecordToggle), so editing it mid-take changes the next take, not this one.
// Switching on needs a range; a range shorter than kMinPunchLengthBeats clears it (and so switches punch off).
bool TransportService::setPunch(double startBeat, double endBeat, bool enabled) {
    giveWay();
    const double start = std::max(0.0, startBeat);
    const double end = std::max(0.0, endBeat);
    if (!(end - start >= kMinPunchLengthBeats)) {
        documentState_.punchStartBeat = 0.0;
        documentState_.punchEndBeat = 0.0;
        documentState_.punchEnabled = false;
        return !enabled;
    }
    documentState_.punchStartBeat = start;
    documentState_.punchEndBeat = end;
    documentState_.punchEnabled = enabled;
    return true;
}

bool TransportService::setBpm(double newBpm) {
    giveWay();
    Command c;
    c.type = Command::Type::SetBpm;
    c.a = std::clamp(newBpm, kMinBpm, kMaxBpm);
    if (!postCommand(c))
        return false;
    documentState_.bpm = c.a;
    rebuildDocumentMap();
    return true;
}

bool TransportService::setTimeSignature(int numerator, int denominator) {
    giveWay();
    if (numerator < 1 || numerator > 64)
        return false;
    // Restrict to note-value denominators; anything else is a caller bug.
    if (denominator != 1 && denominator != 2 && denominator != 4 && denominator != 8 && denominator != 16 &&
        denominator != 32)
        return false;
    Command c;
    c.type = Command::Type::SetTimeSignature;
    c.i = numerator;
    c.j = denominator;
    if (!postCommand(c))
        return false;
    const bool changed =
        documentState_.timeSigNumerator != numerator || documentState_.timeSigDenominator != denominator;
    documentState_.timeSigNumerator = numerator;
    documentState_.timeSigDenominator = denominator;
    rebuildDocumentMap();
    if (changed && onTimeSignatureChanged)
        onTimeSignatureChanged();
    return true;
}

bool TransportService::setTempoChanges(const TempoChangeList& wanted) {
    giveWay();
    if (!isValidTempoChangeList(wanted))
        return false;
    auto changes = wanted;
    changes.quantise();
    if (changes == documentState_.changes)
        return true;
    if (!changeRing->push(changes))
        return false;
    const bool signatureChanged = !sameSignatures(changes, documentState_.changes);
    documentState_.changes = changes;
    rebuildDocumentMap();
    if (signatureChanged && onTimeSignatureChanged)
        onTimeSignatureChanged();
    return true;
}

bool TransportService::setBpmAt(double beat, double newBpm) {
    const double from = documentMap_.segmentAtBeat(beat).startBeat;
    auto changes = documentState_.changes;
    // The segment may only change the meter: the tempo it plays then comes from an earlier change.
    for (int i = changes.count - 1; i >= 0; --i) {
        auto& change = changes.items[(std::size_t)i];
        if (documentMap_.beatOf(change.position()) <= from && change.bpm > 0.0) {
            change.bpm = std::clamp(newBpm, kMinBpm, kMaxBpm);
            return setTempoChanges(changes);
        }
    }
    return setBpm(newBpm);
}

bool TransportService::setTimeSignatureAt(double beat, int numerator, int denominator) {
    const int bar = documentMap_.segmentAtBeat(beat).startBar;
    auto changes = documentState_.changes;
    for (int i = changes.count - 1; i >= 0; --i) {
        auto& change = changes.items[(std::size_t)i];
        if (change.bar <= bar && change.numerator > 0) {
            change.numerator = numerator;
            change.denominator = denominator;
            return setTempoChanges(changes);
        }
    }
    return setTimeSignature(numerator, denominator);
}

void TransportService::rebuildDocumentMap() noexcept {
    documentMap_.rebuild(documentState_.bpm, documentState_.timeSigNumerator, documentState_.timeSigDenominator,
                         documentState_.changes);
    ++tempoMapRevision_;
}

void TransportService::rebuildAudioMap() noexcept {
    tempoMap.setData(bpm_, timeSigNumerator, timeSigDenominator, changes_);
}

// The song key is message-thread state only: it posts no command, so it can never be dropped by a full FIFO.
void TransportService::setSongKey(const std::optional<MusicalScale>& key) {
    giveWay();
    if (sameKey(documentState_.songKey, key))
        return;
    documentState_.songKey = key;
    songKeyPacked_.store(packSongKey(key), std::memory_order_release);
    if (onSongKeyChanged)
        onSongKeyChanged();
}

// Packed so the audio thread can read the key without a lock: the mask is 12 bits, the root 4.
std::uint32_t TransportService::packSongKey(const std::optional<MusicalScale>& key) noexcept {
    if (!key.has_value() || (key->mask & 0xFFF) == 0)
        return 0;
    const auto root = (std::uint32_t)(((key->rootPitchClass % 12) + 12) % 12);
    return (1u << 16) | (root << 12) | (std::uint32_t)(key->mask & 0xFFF);
}

std::optional<MusicalScale> TransportService::unpackSongKey(std::uint32_t packed) {
    if ((packed & (1u << 16)) == 0)
        return std::nullopt;
    MusicalScale key;
    key.rootPitchClass = (int)((packed >> 12) & 0xF);
    key.mask = (std::uint16_t)(packed & 0xFFF);
    return key;
}

// The mirror is updated only once the command is queued, and holds exactly what was queued (the clamped
// bpm, the computed loop flag). It exists because the audio-side snapshot lags until the next tick() and
// never updates at all without an audio device, so saving and dirty tracking must read the requested
// state, never getPositionSnapshot().
bool TransportService::applyDocumentState(const TransportDoc& doc) {
    setSongKey(doc.songKey);
    const bool sigOk = setTimeSignature(doc.timeSigNumerator, doc.timeSigDenominator);
    const bool bpmOk = setBpm(doc.bpm);
    const bool loopOk = setLoop(doc.loopStartBeat, doc.loopEndBeat, doc.loopEnabled);
    setPunch(doc.punchStartBeat, doc.punchEndBeat, doc.punchEnabled);
    const bool changesOk = setTempoChanges(doc.changes);
    return sigOk && bpmOk && loopOk && changesOk;
}

bool TransportService::postCommand(const Command& command) noexcept {
    return commandRing->push(command); // full: drop rather than block, the caller may re-post
}

// -- Audio-thread API ---------------------------------------------------------

void TransportService::prepare(double sampleRate, int maxBlockSize) {
    juce::ignoreUnused(maxBlockSize);
    tempoMap.setSampleRate(sampleRate);
    // Musical position is canonical: keep the beat, re-derive the sample.
    samplePosition = tempoMap.sampleFromBeat(ppqPosition);
    currentBlock = {};
    currentBlock.sampleRate = sampleRate;
    publishSnapshot();
}

void TransportService::drainCommands() noexcept {
    bool mapChanged = false;
    changeRing->drain([this, &mapChanged](const TempoChangeList& changes) {
        changes_ = changes;
        mapChanged = true;
    });
    if (mapChanged) {
        rebuildAudioMap();
        samplePosition = tempoMap.sampleFromBeat(ppqPosition); // beats are canonical
    }
    commandRing->drain([this](const Command& command) { applyCommand(command); });
}

void TransportService::applyCommand(const Command& command) noexcept {
    switch (command.type) {
    case Command::Type::Play:
        playing = true;
        break;
    case Command::Type::Stop:
        playing = false;
        break;
    case Command::Type::LocateBeat:
        ppqPosition = command.a;
        samplePosition = tempoMap.sampleFromBeat(ppqPosition);
        ++locateCount;
        lastLocateBeat = ppqPosition;
        break;
    case Command::Type::SetLoop:
        loopStartPpq = command.a;
        loopEndPpq = command.b;
        looping = command.flag;
        break;
    case Command::Type::SetBpm:
        // Beats are canonical: the musical position survives a tempo change,
        // the sample position is re-derived under the new map.
        bpm_ = command.a;
        rebuildAudioMap();
        samplePosition = tempoMap.sampleFromBeat(ppqPosition);
        break;
    case Command::Type::SetTimeSignature:
        timeSigNumerator = command.i;
        timeSigDenominator = command.j;
        rebuildAudioMap();
        samplePosition = tempoMap.sampleFromBeat(ppqPosition);
        break;
    }
}

const BlockTimeInfo& TransportService::tick(int numSamples) {
    drainCommands();

    const auto& map = tempoMap.data();
    const auto& here = map.segmentAtBeat(ppqPosition);
    currentBlock.blockStartSample = samplePosition;
    currentBlock.numSamples = numSamples;
    currentBlock.startPpq = ppqPosition;
    currentBlock.bpm = map.bpmAtBeat(ppqPosition);
    currentBlock.sampleRate = tempoMap.getSampleRate();
    currentBlock.timeSigNumerator = here.numerator;
    currentBlock.timeSigDenominator = here.denominator;
    currentBlock.playing = playing;
    currentBlock.looping = looping;
    currentBlock.loopStartPpq = loopStartPpq;
    currentBlock.loopEndPpq = loopEndPpq;
    currentBlock.loopWrapSample = -1;
    currentBlock.wrapsAtBlockEnd = false;
    currentBlock.tempoMap = &map;
    currentBlock.bpmAfterWrap = 0.0;

    publishSnapshot(); // block-start state is what this block sounds like

    if (playing && numSamples > 0) {
        std::int64_t endSample = samplePosition + numSamples;
        bool atLoopStart = false;
        currentBlock.endPpq = tempoMap.beatFromSample(endSample);

        if (looping && loopEndPpq > loopStartPpq) {
            const auto loopStartSample = tempoMap.sampleFromBeat(loopStartPpq);
            const auto loopEndSample = tempoMap.sampleFromBeat(loopEndPpq);
            const auto loopLength = std::max<std::int64_t>(1, loopEndSample - loopStartSample);

            // Wrap only when this block crosses the loop end from inside the loop;
            // a locate past the end just plays on.
            if (samplePosition < loopEndSample && endSample >= loopEndSample) {
                const auto wrapAt = loopEndSample - samplePosition; // in [1, numSamples]
                if (wrapAt < numSamples)
                    currentBlock.loopWrapSample = (int)wrapAt;
                else
                    currentBlock.wrapsAtBlockEnd = true;
                endSample = loopStartSample + (endSample - loopEndSample) % loopLength;
                atLoopStart = endSample == loopStartSample;
            }
        }

        samplePosition = endSample;
        // On the loop start the beat is the loop's own, as after a locate: read back from a sample that was rounded up,
        // it would lie past the loop start, and what starts exactly there would be skipped.
        ppqPosition = atLoopStart ? loopStartPpq : tempoMap.beatFromSample(samplePosition);
        if (map.hasTempoChanges())
            averageBlockTempo(currentBlock, ppqPosition);
    } else {
        currentBlock.endPpq = ppqPosition;
    }

    currentBlock.nextStartSample = samplePosition;
    currentBlock.nextStartPpq = ppqPosition;
    return currentBlock;
}

// A block that holds a tempo change gets the average tempo of each of its parts, so consumers that step through it
// linearly still start and end exactly where the transport does. A part inside one tempo keeps that tempo exactly.
void TransportService::averageBlockTempo(BlockTimeInfo& block, double nextPpq) noexcept {
    const auto& map = *block.tempoMap;
    const bool wraps = block.loopWrapSample >= 0;
    const int firstCount = wraps ? block.loopWrapSample : block.numSamples;
    const double firstEnd = wraps ? block.loopEndPpq : block.endPpq;
    if (!map.singleTempoIn(block.startPpq, firstEnd) && firstCount > 0)
        block.bpm = (firstEnd - block.startPpq) * 60.0 * block.sampleRate / (double)firstCount;
    if (!wraps)
        return;
    const int rest = block.numSamples - block.loopWrapSample;
    block.bpmAfterWrap = map.singleTempoIn(block.loopStartPpq, nextPpq) || rest <= 0
                             ? map.bpmAtBeat(block.loopStartPpq)
                             : (nextPpq - block.loopStartPpq) * 60.0 * block.sampleRate / (double)rest;
    block.endPpq = block.loopEndPpq + (nextPpq - block.loopStartPpq); // the loop end plus what played after the wrap
}

// -- Cross-thread publication ---------------------------------------------------

void TransportService::publishSnapshot() noexcept {
    sharedVersion.fetch_add(1); // odd: write in flight
    shared.ppq.store(ppqPosition);
    shared.samplePosition.store(samplePosition);
    const auto& map = tempoMap.data();
    const auto& here = map.segmentAtBeat(ppqPosition);
    const std::int64_t bar = map.barAtBeat(ppqPosition);
    shared.bpm.store(map.bpmAtBeat(ppqPosition));
    shared.barIndex.store(bar);
    shared.barStartPpq.store(map.beatOfBar(bar));
    shared.sampleRate.store(tempoMap.getSampleRate());
    shared.timeSigNumerator.store(here.numerator);
    shared.timeSigDenominator.store(here.denominator);
    shared.playing.store(playing);
    shared.looping.store(looping);
    shared.loopStartPpq.store(loopStartPpq);
    shared.loopEndPpq.store(loopEndPpq);
    shared.locateCount.store(locateCount);
    shared.lastLocateBeat.store(lastLocateBeat);
    // A monotonic clock read (mach_absolute_time on macOS): no lock, no allocation, fine on the audio thread.
    shared.publishedAtMs.store(juce::Time::getMillisecondCounterHiRes());
    sharedVersion.fetch_add(1); // even: write complete
}

TransportService::PositionSnapshot TransportService::getPositionSnapshot() const noexcept {
    PositionSnapshot out;
    for (;;) {
        const auto before = sharedVersion.load();
        if ((before & 1u) != 0u)
            continue; // writer mid-flight; it finishes within the same tick
        out.ppq = shared.ppq.load();
        out.samplePosition = shared.samplePosition.load();
        out.bpm = shared.bpm.load();
        out.barIndex = shared.barIndex.load();
        out.barStartPpq = shared.barStartPpq.load();
        out.sampleRate = shared.sampleRate.load();
        out.timeSigNumerator = shared.timeSigNumerator.load();
        out.timeSigDenominator = shared.timeSigDenominator.load();
        out.playing = shared.playing.load();
        out.looping = shared.looping.load();
        out.loopStartPpq = shared.loopStartPpq.load();
        out.loopEndPpq = shared.loopEndPpq.load();
        out.locateCount = shared.locateCount.load();
        out.lastLocateBeat = shared.lastLocateBeat.load();
        out.publishedAtMs = shared.publishedAtMs.load();
        if (sharedVersion.load() == before)
            return out;
    }
}

juce::Optional<juce::AudioPlayHead::PositionInfo> TransportService::getPosition() const {
    const auto snap = getPositionSnapshot();
    juce::AudioPlayHead::PositionInfo info;
    info.setBpm(snap.bpm);
    info.setTimeSignature(juce::AudioPlayHead::TimeSignature{snap.timeSigNumerator, snap.timeSigDenominator});
    info.setPpqPosition(snap.ppq);
    info.setTimeInSamples(snap.samplePosition);
    if (snap.sampleRate > 0.0)
        info.setTimeInSeconds((double)snap.samplePosition / snap.sampleRate);
    info.setIsPlaying(snap.playing);
    info.setIsLooping(snap.looping);
    if (snap.looping)
        info.setLoopPoints(juce::AudioPlayHead::LoopPoints{snap.loopStartPpq, snap.loopEndPpq});

    info.setPpqPositionOfLastBarStart(snap.barStartPpq);
    info.setBarCount(snap.barIndex);
    return info;
}

} // namespace synth
