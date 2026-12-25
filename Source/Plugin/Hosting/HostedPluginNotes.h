#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <juce_audio_basics/juce_audio_basics.h>

namespace synth {

/** Audio thread only, no allocation. The notes a hosted plugin was told are on, and the note-offs it still has to be
 *  told about because they arrived in a block it was not called for (muted or bypassed). */
class HostedPluginNotes {
public:
    /** Room the owed note-offs can take in a MidiBuffer: 3 bytes under a 6-byte event header, every note. */
    static constexpr int kMaxNoteOffBytes = 16 * 128 * (3 + 6);

    void reset() noexcept {
        for (auto& notes : held_)
            notes.reset();
        for (auto& notes : owed_)
            notes.reset();
        owesNoteOffs_ = false;
    }

    /** The events of a block the plugin is about to be given. */
    void delivered(const juce::MidiBuffer& midi) noexcept {
        for (const auto metadata : midi) {
            const auto event = read(metadata);
            if (event.kind == Kind::On)
                held_[event.channel].set(event.note);
            else if (event.kind == Kind::Off)
                held_[event.channel].reset(event.note);
            else if (event.kind == Kind::AllOff)
                held_[event.channel].reset();
        }
    }

    /** The events of a block the plugin is not called for. A note that starts here is never owed anything. */
    void skipped(const juce::MidiBuffer& midi) noexcept {
        for (const auto metadata : midi) {
            const auto event = read(metadata);
            if (event.kind == Kind::Off && held_[event.channel].test(event.note)) {
                held_[event.channel].reset(event.note);
                owed_[event.channel].set(event.note);
                owesNoteOffs_ = true;
            } else if (event.kind == Kind::AllOff && held_[event.channel].any()) {
                owed_[event.channel] |= held_[event.channel];
                held_[event.channel].reset();
                owesNoteOffs_ = true;
            }
        }
    }

    bool owesNoteOffs() const noexcept { return owesNoteOffs_; }

    /** Appends every owed note-off at sample 0 and forgets them. `out` needs kMaxNoteOffBytes of room. */
    void takeNoteOffs(juce::MidiBuffer& out) noexcept {
        for (std::size_t channel = 0; channel < owed_.size(); ++channel) {
            if (owed_[channel].none())
                continue;
            for (std::size_t note = 0; note < owed_[channel].size(); ++note)
                if (owed_[channel].test(note))
                    out.addEvent(juce::MidiMessage::noteOff((int)channel + 1, (int)note), 0);
            owed_[channel].reset();
        }
        owesNoteOffs_ = false;
    }

private:
    enum class Kind { Other, On, Off, AllOff };
    struct Event {
        Kind kind = Kind::Other;
        std::size_t channel = 0;
        std::size_t note = 0;
    };

    // The raw bytes, not getMessage(): that allocates for a long sysex.
    static Event read(const juce::MidiMessageMetadata& metadata) noexcept {
        if (metadata.numBytes < 3)
            return {};
        const int status = metadata.data[0] & 0xf0;
        const auto channel = (std::size_t)(metadata.data[0] & 0x0f);
        const auto first = (std::size_t)(metadata.data[1] & 0x7f);
        if (status == 0x90 && metadata.data[2] > 0)
            return {Kind::On, channel, first};
        if (status == 0x80 || status == 0x90)
            return {Kind::Off, channel, first};
        if (status == 0xb0 && (first == 120 || first == 123)) // all sound off, all notes off
            return {Kind::AllOff, channel, 0};
        return {};
    }

    std::array<std::bitset<128>, 16> held_;
    std::array<std::bitset<128>, 16> owed_;
    bool owesNoteOffs_ = false;
};

} // namespace synth
