// Concern: the Hardware module -- which of the block's MIDI reaches the external synth, and the promise that every
// note sent is ended.
#include "HardwareModule.h"

#include "AudioEngine/MidiInputSources.h"
#include "Transport/BlockContinuity.h"
#include "Transport/TransportService.h"
#include <algorithm>

namespace {
constexpr int kPedal = 64;
constexpr int kAllSoundOff = 120;
constexpr int kAllNotesOff = 123;
constexpr std::uint8_t kReleaseVelocity = 64;
constexpr std::uint8_t kMaxDropped = 255;
const juce::Identifier kPortId("port"), kPortName("portName");
} // namespace

HardwareModule::HardwareModule()
    : ModuleBase("Hardware", 0, kNumOutputs, StereoAudio::Declared) {
    juce::StringArray channels;
    for (int channel = 1; channel <= 16; ++channel)
        channels.add(juce::String(channel));
    addParameter(channelParam_ =
                     new juce::AudioParameterChoice(juce::ParameterID("channel", 1), "Channel", channels, 0));
    addParameter(ownKeysParam_ = new juce::AudioParameterBool(juce::ParameterID("sendOwnKeys", 1),
                                                              "Send Its Own Keys Back", false));
    addMuteParameter();
}

HardwareModule::~HardwareModule() {
    if (const auto link = link_.lock())
        link->moduleGone(getInstanceSerial());
}

// -- Message thread ------------------------------------------------------------------------------------------------

void HardwareModule::setPort(const synth::MidiPortRef& port) {
    if (port == port_)
        return;
    port_ = port;
    portChanges_.sendChangeMessage();
    if (const auto link = link_.lock())
        link->portChosen();
}

void HardwareModule::setPortStatus(PortStatus status) {
    if (status == status_)
        return;
    status_ = status;
    portChanges_.sendChangeMessage();
}

void HardwareModule::setSilentSpans(std::vector<BeatSpan> spans) {
    std::sort(spans.begin(), spans.end(), [](const BeatSpan& a, const BeatSpan& b) { return a.start < b.start; });
    silentSpans_.publish(std::make_unique<std::vector<BeatSpan>>(std::move(spans)));
}

void HardwareModule::connect(std::shared_ptr<synth::HardwareNoteSlot> slot, int slotIndex,
                             std::weak_ptr<synth::HardwareMidiLink> link) {
    slotOwner_ = std::move(slot);
    slotIndex_ = slotIndex;
    link_ = std::move(link);
    slot_.store(slotOwner_.get(), std::memory_order_release);
}

juce::var HardwareModule::getExtraState() const {
    // Always there, "none" included, so an undo back to it is an undo.
    auto* state = new juce::DynamicObject();
    state->setProperty(kPortId, port_.identifier);
    state->setProperty(kPortName, port_.name);
    return juce::var(state);
}

void HardwareModule::setExtraState(const juce::var& state) {
    setPort({state.getProperty(kPortId, {}).toString(), state.getProperty(kPortName, {}).toString()});
}

LogicalPort HardwareModule::mapOutputChannel(int raw) const {
    LogicalPort port;
    port.role = PortRole::Other;
    port.isPolyGroupHead = false;
    if (raw != 0 && raw != kRightBase)
        return port;
    port.role = PortRole::Audio;
    port.visibleJackIndex = raw == kRightBase && isDualIO() ? 1 : 0;
    port.isPolyGroupHead = raw == 0 || isDualIO();
    if (raw == 0 && !isDualIO()) {
        port.polyVoiceSpan = 2; // the one jack owns both legs, kRightBase apart
        port.voiceStride = kRightBase;
    }
    return port;
}

// -- Render --------------------------------------------------------------------------------------------------------

void HardwareModule::prepareToPlay(double sampleRate, int samplesPerBlock) {
    juce::ignoreUnused(sampleRate, samplesPerBlock);
    // keys_ stays: the notes are still sounding on the synth, and a device restart lets go of them by itself, which
    // the next block sees as a new generation.
    wasPlaying_ = false;
}

const synth::BlockTimeInfo* HardwareModule::blockInfo() const noexcept {
    auto* transport = dynamic_cast<synth::TransportService*>(getPlayHead());
    return transport != nullptr ? &transport->getCurrentBlockInfo() : nullptr;
}

// A stop, or a position that does not carry on from the last block. A loop wrap carries on.
bool HardwareModule::transportJumped() noexcept {
    const auto* info = blockInfo();
    const bool playing = info != nullptr && info->playing;
    const bool jumped = wasPlaying_ && (!playing || info->blockStartSample != expectedStart_);
    wasPlaying_ = playing;
    if (playing)
        expectedStart_ = synth::predictNextBlockStart(*info);
    return jumped;
}

void HardwareModule::processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    buffer.clear();
    silentSpans_.adopt();
    const bool jumped = transportJumped();
    auto* slot = slot_.load(std::memory_order_acquire);
    if (slot == nullptr || !slot->sending) {
        forgetKeys();
        return;
    }
    slot->rendered = true;
    if (slot->generation != generation_) {
        forgetKeys(); // the sender has let go of all of it
        generation_ = slot->generation;
    }
    if (isBypassed()) {
        release(*slot, 0, true);
        return;
    }
    if (isMuted()) {
        release(*slot, 0, true);
        return;
    }
    if (const int channel = channelParam_->getIndex(); channel != sentChannel_) {
        release(*slot, 0, true); // on the channel it was sent on
        sentChannel_ = channel;
    }
    if (jumped)
        release(*slot, 0, false);
    sendBlock(*slot, midiMessages, buffer.getNumSamples());
}

bool HardwareModule::Silence::covers(int sample) const noexcept {
    for (int i = 0; i < count; ++i)
        if (sample >= ranges[(std::size_t)i].start && sample < ranges[(std::size_t)i].end)
            return true;
    return false;
}

// More spans in one block than there is room for: the rest of the block is silent, which never plays a wrong note.
void HardwareModule::Silence::add(int start, int end, int numSamples) noexcept {
    if (start >= end)
        return;
    if (count == (int)ranges.size()) {
        ranges.back().end = numSamples;
        return;
    }
    ranges[(std::size_t)count++] = {start, end};
}

// The spans in samples of this block, in order, placed by the rule Track In places its notes by, so a note that starts
// with a span is inside it and one that starts at its end is not.
HardwareModule::Silence HardwareModule::silenceInBlock(int numSamples) const noexcept {
    Silence silence;
    const auto* spans = silentSpans_.current();
    const auto* info = blockInfo();
    if (spans == nullptr || spans->empty() || info == nullptr || !info->playing || numSamples <= 0)
        return silence;
    const bool wraps = info->loopWrapSample >= 0 && info->loopWrapSample < numSamples;
    const auto addRange = [&](double from, double perSample, int first, int end) {
        const double to = from + perSample * (end - first);
        for (const auto& span : *spans) {
            if (!(perSample > 0.0) || span.end <= from || span.start >= to)
                continue;
            const int start =
                span.start <= from ? first : synth::blockOffsetOfBeat(span.start, from, perSample, first, end - 1);
            const int stop = span.end >= to ? end : synth::blockOffsetOfBeat(span.end, from, perSample, first, end - 1);
            silence.add(start, stop, numSamples);
        }
    };
    addRange(info->startPpq, info->beatsPerSample(), 0, wraps ? info->loopWrapSample : numSamples);
    if (wraps)
        addRange(info->loopStartPpq, info->beatsPerSampleAfterWrap(), info->loopWrapSample, numSamples);
    return silence;
}

void HardwareModule::sendBlock(synth::HardwareNoteSlot& slot, const juce::MidiBuffer& midi, int numSamples) {
    const auto silence = silenceInBlock(numSamples);
    int nextSilence = 0;
    const auto enterSilenceUpTo = [&](int sample) {
        for (; nextSilence < silence.count && silence.ranges[(std::size_t)nextSilence].start <= sample; ++nextSilence)
            release(slot, silence.ranges[(std::size_t)nextSilence].start, false);
    };
    for (const auto metadata : midi) {
        const int sample = std::clamp(metadata.samplePosition, 0, std::max(0, numSamples - 1));
        enterSilenceUpTo(sample);
        sendMessage(slot, metadata.data, metadata.numBytes, sample, silence.covers(sample));
    }
    enterSilenceUpTo(numSamples);
}

// The loop guard's question is asked of the message as it came in, before its channel changes. A clip's message that
// happens to equal one just played on the synth is dropped too; the synth has already sounded that one itself.
void HardwareModule::sendMessage(synth::HardwareNoteSlot& slot, const std::uint8_t* data, int size, int sample,
                                 bool silent) {
    if (size < 2 || size > 3 || data[0] < 0x80 || data[0] >= 0xF0)
        return; // SysEx, clock and the like are not the track's
    const int status = data[0] & 0xF0;
    if (size != (status == 0xC0 || status == 0xD0 ? 2 : 3))
        return;
    const std::uint32_t from =
        slot.inputs != nullptr ? slot.inputs->recentSources(data, size, slot.nowMs, slot.windowMs) : 0;
    const bool live = from != 0;
    const bool echo = !ownKeysParam_->get() && (from & slot.ownInputs.load(std::memory_order_acquire)) != 0;
    if (status == 0x90 && data[2] != 0) {
        sendNoteOn(slot, data, sample, echo, live, silent);
        return;
    }
    if (status == 0x80 || status == 0x90) {
        sendNoteOff(slot, data, sample, echo);
        return;
    }
    if (status == 0xB0 && (data[1] == kAllSoundOff || data[1] >= kAllNotesOff)) {
        // Only what came in on this cable: other tracks may play on the same port and channel.
        releaseInputChannel(slot, data[0] & 0x0F, sample);
        return;
    }
    const bool pedal = status == 0xB0 && data[1] == kPedal;
    const bool pedalUp = pedal && data[2] == 0;
    if (echo && !(pedalUp && pedalDown_))
        return;
    if (silent && !live && !pedalUp)
        return;
    if (pedal) {
        pedalDown_ = !pedalUp;
        pedalLive_ = live;
        anyKey_ = true;
    }
    const std::uint8_t out[3] = {(std::uint8_t)(status | sentChannel_), data[1], size == 3 ? data[2] : std::uint8_t{0}};
    slot.add(sample, out, size);
}

void HardwareModule::sendNoteOn(synth::HardwareNoteSlot& slot, const std::uint8_t* data, int sample, bool echo,
                                bool live, bool silent) {
    auto& entry = key(data[0] & 0x0F, data[1]);
    if (echo) {
        entry.dropped = (std::uint8_t)std::min(entry.dropped + 1, (int)kMaxDropped);
        anyKey_ = true;
        return;
    }
    if (silent && !live)
        return;
    entry.sent = true;
    entry.live = live;
    anyKey_ = true;
    const std::uint8_t out[3] = {(std::uint8_t)(0x90 | sentChannel_), data[1], data[2]};
    slot.add(sample, out, 3);
}

// Its note-on decided already: an "off" is kept back only for a note-on that was, so nothing that was sent can be left
// sounding. At worst a clip's note ends when a key of the same pitch is let go.
void HardwareModule::sendNoteOff(synth::HardwareNoteSlot& slot, const std::uint8_t* data, int sample, bool echo) {
    auto& entry = key(data[0] & 0x0F, data[1]);
    if (entry.dropped > 0 && (echo || !entry.sent)) {
        --entry.dropped;
        return;
    }
    if (entry.sent)
        endKey(slot, data[0] & 0x0F, data[1], (data[0] & 0xF0) == 0x80 ? data[2] : kReleaseVelocity, sample);
}

// Two input channels can hold one key of the one output channel: the last to let go ends it.
void HardwareModule::endKey(synth::HardwareNoteSlot& slot, int inputChannel, int pitch, std::uint8_t velocity,
                            int sample) noexcept {
    key(inputChannel, pitch).sent = false;
    for (int other = 0; other < 16; ++other)
        if (key(other, pitch).sent)
            return;
    const std::uint8_t off[3] = {(std::uint8_t)(0x80 | sentChannel_), (std::uint8_t)pitch, velocity};
    slot.add(sample, off, 3);
}

void HardwareModule::releaseInputChannel(synth::HardwareNoteSlot& slot, int inputChannel, int sample) noexcept {
    for (int pitch = 0; pitch < 128; ++pitch)
        if (key(inputChannel, pitch).sent)
            endKey(slot, inputChannel, pitch, kReleaseVelocity, sample);
}

void HardwareModule::release(synth::HardwareNoteSlot& slot, int sample, bool liveToo) noexcept {
    if (!anyKey_)
        return;
    for (int channel = 0; channel < 16; ++channel)
        for (int pitch = 0; pitch < 128; ++pitch)
            if (const auto& entry = key(channel, pitch); entry.sent && (liveToo || !entry.live))
                endKey(slot, channel, pitch, kReleaseVelocity, sample);
    if (pedalDown_ && (liveToo || !pedalLive_)) {
        const std::uint8_t up[3] = {(std::uint8_t)(0xB0 | sentChannel_), (std::uint8_t)kPedal, 0};
        slot.add(sample, up, 3);
        pedalDown_ = false;
    }
    if (liveToo)
        forgetKeys();
}

void HardwareModule::forgetKeys() noexcept {
    if (!anyKey_)
        return;
    keys_.fill({});
    pedalDown_ = pedalLive_ = anyKey_ = false;
}
