#pragma once

// SketchHistory.h -- the "Draw or type" box's own undo and redo, over whole sketches (copies are cheap: frames are
// shared). It ends with the box; what Use writes is one step of the app's.
#include "Modules/WavetableOscillatorModule/TableSketch.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace synth::ui {

class SketchHistory {
public:
    static constexpr size_t kMaxSteps = 200;
    static constexpr juce::uint32 kTypingRunMs = 700; ///< letters typed closer together than this are one step

    /** Call before a change, with the sketch as it stands. */
    void record(const wavetable::TableSketch& before, bool typing = false) {
        const auto now = juce::Time::getMillisecondCounter();
        const bool joins = typing && typing_ && now - lastMs_ < kTypingRunMs && !past_.empty();
        typing_ = typing;
        lastMs_ = now;
        future_.clear();
        if (joins)
            return;
        past_.push_back(before);
        if (past_.size() > kMaxSteps)
            past_.erase(past_.begin());
    }

    /** The sketch to go back to, or on to; nothing when there is none. */
    std::optional<wavetable::TableSketch> undo(const wavetable::TableSketch& now) { return step(past_, future_, now); }
    std::optional<wavetable::TableSketch> redo(const wavetable::TableSketch& now) { return step(future_, past_, now); }
    bool isEmpty() const noexcept { return past_.empty() && future_.empty(); }

private:
    using Steps = std::vector<wavetable::TableSketch>;
    std::optional<wavetable::TableSketch> step(Steps& from, Steps& to, const wavetable::TableSketch& now) {
        typing_ = false;
        if (from.empty())
            return std::nullopt;
        to.push_back(now);
        auto next = std::move(from.back());
        from.pop_back();
        return next;
    }

    Steps past_, future_;
    bool typing_ = false;
    juce::uint32 lastMs_ = 0;
};

} // namespace synth::ui
