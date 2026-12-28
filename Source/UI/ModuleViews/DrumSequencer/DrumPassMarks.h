#pragma once

#include "UI/DrumMachine/DrumPatternHost.h"
#include "UI/Layout/UIAnimation.h"
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace synth::ui {

/** The hits a pass adds to or skips from the drawn pattern, easing from one pass to the next. The owner says which they
 *  are; this fades them and names each cell to repaint. */
class DrumPassMarks {
public:
    using Cell = std::pair<int, int>; ///< pitch, step

    /** `owner` runs the frames and must outlive this. */
    explicit DrumPassMarks(juce::Component& owner);
    ~DrumPassMarks();

    /** Called for each cell whose look moved. */
    std::function<void(Cell cell)> repaintCell;

    void show(std::set<Cell> skipped, std::set<Cell> added);
    /** The same, at once: the grid behind the marks is another one. */
    void snap(std::set<Cell> skipped, std::set<Cell> added);

    /** How strongly a drawn hit shows: 1, or less while the pass skips it. */
    float hitShare(int pitch, int step) const;
    const std::vector<DrumPatternHost::AddedHit>& addedHits() const noexcept { return drawn_; }
    int skippedCount() const noexcept { return (int)skipped_.size(); }
    int addedCount() const noexcept { return (int)added_.size(); }

private:
    struct Level {
        float now = 0.0f;
        float from = 0.0f;
        float to = 0.0f;
    };
    using Levels = std::map<Cell, Level>;
    static bool aim(Levels& levels, const std::set<Cell>& cells);
    void step(float t);
    void rebuildDrawn();

    juce::Component& owner_;
    std::set<Cell> skipped_, added_;
    Levels skips_, adds_;
    std::vector<DrumPatternHost::AddedHit> drawn_;
    juce::VBlankAnimatorUpdater vblank_;
    AnimationDriver anim_;
};

} // namespace synth::ui
