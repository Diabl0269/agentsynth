#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

class ModuleBase;

namespace synth {

/** A track's MIDI input id for a module on the canvas: "canvas:" and the module's uuid. */
juce::String canvasMidiInputId(const juce::String& nodeUuid);
/** The uuid in a canvas input id; empty for a hardware input's id. */
juce::String canvasMidiSourceUuid(const juce::String& midiInputId);

/** The notes one canvas module sent out in the current render pass. write() runs on whichever thread renders the
 *  module; the audio thread reads it once the graph is done. Neither allocates, locks or logs. */
class CanvasMidiLane {
public:
    static constexpr int kMaxEventsPerPass = 512;
    static constexpr int kNumChannels = 16;
    struct Event {
        int samplePosition = 0; // in the render pass
        std::uint8_t bytes[3] = {0, 0, 0};
    };

    /** Keeps the note on/offs of `midi`; a full lane drops the rest and says so. */
    void write(const juce::MidiBuffer& midi) noexcept;
    void clear() noexcept {
        count_ = 0;
        overrun_ = false;
    }
    const Event* begin() const noexcept { return events_.data(); }
    const Event* end() const noexcept { return events_.data() + count_; }
    bool overran() const noexcept { return overrun_; }

    /** Note-ons seen on `channel` (1..16); only ever grows. The stamp is higher for a channel heard later. Any
     *  thread. */
    std::uint32_t getNoteCount(int channel) const noexcept;
    std::uint32_t getNoteStamp(int channel) const noexcept;

private:
    std::array<Event, kMaxEventsPerPass> events_;
    int count_ = 0;
    bool overrun_ = false;
    std::array<std::atomic<std::uint32_t>, kNumChannels> noteCounts_{};
    std::array<std::atomic<std::uint32_t>, kNumChannels> noteStamps_{};
    std::atomic<std::uint32_t> nextStamp_{0};
};

/**
 * @brief The canvas modules (sequencers, the on-screen keyboard) that tracks use as their MIDI input.
 *
 * One fixed lane per module a track listens to, filled as the module finishes rendering and read by the recorder after
 * the graph. docs/timeline/transport.md#recording-from-a-canvas-module.
 *
 * Threads: setWanted(), attach() and sourceFor() message thread; beginPass() and the lanes' events audio thread; the
 * note counts any thread. A lane belongs to the module's uuid, not to its processor, so a module deleted and brought
 * back by undo keeps its lane.
 */
class CanvasMidiSources {
public:
    static constexpr int kMaxSources = 32;
    static constexpr int kNoSource = -1;
    static constexpr int kFirstSource = 1000; // above every hardware lane; a number is never given out twice

    /** True for a module a track can record from. */
    static bool canRecordFrom(const juce::AudioProcessor* processor);

    /** The modules tracks listen to now: each gets a lane, and is pointed at it (attach()). `drain` returns once every
     *  render pass already started is over; it is called only when a lane no track wants moves to another module. */
    void setWanted(const std::vector<juce::String>& uuids, juce::AudioProcessorGraph& graph,
                   const std::function<void()>& drain);
    /** Points each wanted module that is in `graph` at its lane: after every change of the graph. */
    void attach(juce::AudioProcessorGraph& graph);

    /** The source number of a module a track listens to, in the graph or not; kNoSource for one without a lane. */
    int sourceFor(const juce::String& uuid) const;
    /** Like MidiInputSources' counts, for a number sourceFor() gave; 0 for any other. Any thread. */
    std::uint32_t getNoteCount(int source, int channel) const noexcept;
    std::uint32_t getNoteStamp(int source, int channel) const noexcept;

    /** Empties the lanes: before the graph renders each pass. */
    void beginPass() noexcept;
    /** Calls fn(source, lane) for every lane that has notes of this pass. */
    template <typename Fn>
    void forEachWithNotes(Fn&& fn) const noexcept {
        for (const auto& slot : slots_)
            if (const int source = slot.source.load(std::memory_order_acquire); source != kNoSource)
                if (slot.lane.begin() != slot.lane.end())
                    fn(source, slot.lane);
    }

private:
    struct Slot {
        std::atomic<int> source{kNoSource};
        juce::String uuid; // message thread only
        CanvasMidiLane lane;
    };
    const Slot* slotOf(int source) const noexcept;

    std::array<Slot, kMaxSources> slots_;
    int nextSource_ = kFirstSource; // message thread only
};

} // namespace synth
