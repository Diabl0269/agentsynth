#pragma once

// TableSketch.h -- what the "Draw or type" box edits: one shape that is drawn or typed (DrawnFormula) and, for a
// wavetable, the frames around it. No UI and a value, so the box's undo steps are copies of it. Message thread.
//
// Which frames a typed formula makes: one with w makes the whole table; one without makes the whole table too while the
// box shows one picture, and only the frame being edited once the frames are shown (showFrames).
#include "DrawnTable.h"
#include "Modules/Shapes/DrawnFormula.h"
#include <functional>

namespace wavetable {

class TableSketch {
public:
    /** One shape and no frames: a lane's or an LFO's. */
    TableSketch() = default;
    explicit TableSketch(synth::shapes::DrawnFormula shape);
    /** The table playing, on its frame `frame`; `formula` is the text it was made from, if any. */
    TableSketch(DrawnTable table, int frame, const juce::String& formula);

    const synth::shapes::DrawnFormula& shape() const noexcept { return shape_; }
    bool isTable() const noexcept { return table_.has_value(); }
    bool isUsable() const noexcept { return shape_.isUsable(); }
    /** The formula that makes the whole table; none when the frames do. */
    std::optional<synth::shapes::ShapeFormula> wholeFormula() const;
    /** The frames as they play now, a whole formula's included; empty without a table. */
    const DrawnTable& table() const;
    int frame() const noexcept { return frame_; }
    int numFrames() const { return (int)table().frames.size(); }

    void type(const juce::String& text);
    void draw(synth::LfoCustomWave wave);
    /** From now on an edit is for one frame. */
    void showFrames();
    bool framesShown() const noexcept { return framesShown_; }

    /** With `all`, a stroke, a formula, a harmonic or a tidy changes every frame, not only the one on show. */
    void setChangesAll(bool all) noexcept { changesAll_ = all; }
    bool changesAll() const noexcept { return changesAll_; }

    void select(int frame);
    /** A copy of the frame on show, after it. False when the table is full, as for addFrames. */
    bool duplicateFrame();
    /** Moves the frame on show by `delta` places. */
    bool moveFrame(int delta);
    bool moveFrameTo(int from, int to);
    /** False for the last one. */
    bool removeFrame();
    /** Adds what fits of `added` after the frame on show and shows the first of them. */
    bool addFrames(const std::vector<FramePtr>& added);
    /** Replaces the whole table. */
    void setTable(DrawnTable table);
    void setBetween(DrawnTable::Between between);
    void tidy(Tidy tidy);
    void setHarmonics(const HarmonicChanges& changes);
    std::vector<Harmonic> harmonics() const;
    /** Only for a table. */
    const FramePtr& shownFrame() const;

    bool operator==(const TableSketch& other) const;

private:
    void ownFrames();
    void showFrame();
    void replaceFrame(FramePtr frame);
    void changeEach(const std::function<FramePtr(const FramePtr&)>& change);

    synth::shapes::DrawnFormula shape_;
    std::optional<DrawnTable> table_;         ///< behind a whole formula: the frames it replaces, until it is baked
    mutable std::optional<DrawnTable> baked_; ///< a whole formula's frames, made when they are first asked for
    int frame_ = 0;
    bool whole_ = false;
    bool framesShown_ = false;
    bool changesAll_ = false;
};

} // namespace wavetable
