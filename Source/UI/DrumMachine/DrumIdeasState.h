#pragma once

#include "DrumIdeas.h"
#include <array>
#include <functional>

// What the drum Ideas popover remembers while it is open: for each of its two sides, the slider value, the pattern the
// takes were made from, the takes and which of them is in the clip. No component, so the rules are tested without a
// window. docs/timeline/drum-machine.md#ideas.
namespace synth::ui::drumideas {

enum class Side { Change, Randomize };
constexpr int kTakes = 3;

/** True when two note lists are the same music: every field but the ids, in any order. */
bool samePattern(std::vector<synth::MidiNote> a, std::vector<synth::MidiNote> b);

class DrumIdeasState {
public:
    using Notes = std::vector<synth::MidiNote>;

    /** `nextSeed` gives a new seed per call. */
    explicit DrumIdeasState(std::function<int()> nextSeed);

    /**
     * The clip as it is now. A side keeps its takes while the clip (and its grid and length) is the pattern they were
     * made from, or one of them; anything else clears them.
     */
    void sync(const Notes& notes, const Grid& grid);

    void setStyle(std::optional<Style> style) { style_ = style; }
    void setAmount(Side side, int percent) { of(side).amount = percent; }
    int amount(Side side) const { return of(side).amount; }
    void setKeep(bool keep) { keep_ = keep; }
    /** The toggle, which an empty pattern overrules (nothing to keep): the takes and the count both use this. */
    bool keepsKickAndSnare() const { return keep_ && !base(Side::Randomize).empty(); }

    /** Three new takes of the clip. */
    void make(Side side);
    /** The same takes' seeds again with the current settings; false when there are no takes. */
    bool remake(Side side);

    const std::vector<Notes>& takes(Side side) const { return of(side).takes; }
    /** The take that is the clip now, or -1. */
    int used(Side side) const { return of(side).used; }
    /** What the side's takes and counts are measured against. */
    const Notes& base(Side side) const { return of(side).base; }
    const Notes& notes() const { return notes_; }
    const Grid& grid() const { return grid_; }

private:
    struct SideState {
        int amount = 40;
        Notes base;
        Grid baseGrid;
        std::vector<Notes> takes;
        std::array<int, kTakes> seeds{};
        int used = -1;
    };

    SideState& of(Side side) { return sides_[static_cast<size_t>(side)]; }
    const SideState& of(Side side) const { return sides_[static_cast<size_t>(side)]; }
    void generate(Side side);
    void rebase(SideState& state);

    std::function<int()> nextSeed_;
    std::array<SideState, 2> sides_;
    Notes notes_;
    Grid grid_;
    std::optional<Style> style_;
    bool keep_ = false;
};

} // namespace synth::ui::drumideas
