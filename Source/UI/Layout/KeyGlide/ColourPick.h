// ColourPick.h -- how a surface that shows an edited colour tells a colour picked in one step (a favourite, a typed
// value, an arrow key, Escape), which eases like an undo, from a colour dragged in the picker, which it follows
// directly (docs/layout/undo-glide.md, "A picked colour glides, a dragged one does not"). Message thread only.
// Include it from a .cpp: a surface's header needs only the int takeSince() keeps.
#pragma once

namespace synth::ui {

/** While one lives, every colour written to a model belongs to that pick or drag. */
class ColourPick {
public:
    enum class Kind { None, Pick, Drag };

    explicit ColourPick(Kind kind) noexcept;
    ~ColourPick();
    ColourPick(const ColourPick&) = delete;
    ColourPick& operator=(const ColourPick&) = delete;

    /** True inside a pick: for a surface that syncs in the same call that wrote the colour. */
    static bool isPicking() noexcept;

    /** For a surface that syncs later (a timer, a change message): true when this sync belongs to a pick, that is
     *  inside one, or the first look since one that no drag followed. `seen` is the surface's own memory of how far it
     *  has looked; started at kNeverLooked, its first look only catches up. */
    static bool takeSince(int& seen) noexcept;
    /** The drag half of takeSince(), for a surface that eases every other colour change (a switch of the shape it
     *  shows) and so has to know when one was dragged and must land at once. */
    static bool draggedSince(int& seen) noexcept;
    static constexpr int kNeverLooked = -1;

private:
    Kind outer_;
};

} // namespace synth::ui
