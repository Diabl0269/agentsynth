// DrumMachineComponent: a hit in the grid and its bars in the lanes are one value, so a live drag of either shows on
// both, and the hit's tooltip says so. Display only: the notes, and every path that writes them, keep reading `cells_`.
// docs/timeline/drum-machine.md#lanes-under-the-grid.

#include "DrumHitBlocks.h"
#include "DrumMachineComponent.h"

#include "ShortcutManager/ShortcutManager.h"

namespace synth::ui {

drumgrid::CellHits DrumMachineComponent::shownHits(drumgrid::CellKey key) const {
    return shownHits(static_cast<int>(key / 1000000), static_cast<int>(key % 1000000));
}

// What a cell shows: its notes, with the value a live drag (the grid's own, or a lane's) is giving it.
drumgrid::CellHits DrumMachineComponent::shownHits(int pitch, int step) const {
    const auto it = cells_.find(drumgrid::cellKey(pitch, step));
    if (it == cells_.end())
        return {};
    auto hits = it->second;
    if (gesture_.kind == Gesture::Kind::Velocity && gesture_.pitch == pitch && gesture_.cell.step == step)
        drumgrid::shiftLoudness(hits, gesture_.previewVelocity);
    if (pitch == selectedPitch_)
        for (const auto& band : bands_)
            if (const auto value = band.lane->previewAt(step))
                setDrumLaneValue(band.lane->getKind(), hits, *value);
    return hits;
}

// The lanes show one row, so only a drag on that row has a bar to move.
void DrumMachineComponent::linkGridDragToLane() {
    auto& lane = getLane(DrumLaneKind::Loudness);
    if (gesture_.kind == Gesture::Kind::Velocity && gesture_.pitch == selectedPitch_)
        lane.showLinked(gesture_.cell.step, gesture_.previewVelocity);
    else
        lane.clearLinked();
}

// A sample of a lane drag (or its end): the grid repaints, and a previewed hit drops any undo glide still running.
void DrumMachineComponent::showLanePreview() {
    for (const auto& band : bands_)
        for (const auto& hit : band.lane->getHits())
            if (band.lane->previewAt(hit.step))
                forgetVelocityGlides(drumgrid::cellKey(selectedPitch_, hit.step));
    repaint(gridRegion());
}

// A cell of several hits says how many and how loud each is; a drag moves them all.
juce::String DrumMachineComponent::describeHitTooltip(Cell cell) const {
    const int stacked = getStackedHitCount(cell.row, cell.step);
    const auto text = stacked > 1 ? juce::String(stacked) + " hits here, loudness " +
                                        drumblocks::loudnessList(shownHits(getLanePitch(cell.row), cell.step))
                                  : "Loudness " + juce::String(getCellVelocity(cell.row, cell.step));
    const auto louder = shortcutHintFor(shortcuts_, "drumMachineLouder",
                                        juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0));
    const auto softer = shortcutHintFor(shortcuts_, "drumMachineSofter",
                                        juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0));
    return formatShortcutHint(text + ". Drag up or down to change it",
                              louder.isNotEmpty() && softer.isNotEmpty() ? louder + " / " + softer : juce::String());
}

// The handle's tooltip while the pointer is on it, naming the two step actions' keys; over a hit, its loudness and the
// drag that changes it ("2 hits here, loudness 100 and 60" when the cell holds more than one note); the grid's own
// otherwise.
juce::String DrumMachineComponent::getTooltip() {
    if (hoverEdgeRow_ < 0) {
        const auto cell = hoverPos_ ? cellAt(*hoverPos_) : std::nullopt;
        const bool hit =
            cell && ghostSourceStep(cell->row, cell->step) < 0 && getCellVelocity(cell->row, cell->step) > 0;
        return hit ? describeHitTooltip(*cell) : SettableTooltipClient::getTooltip();
    }
    const auto shorter = shortcutHintFor(shortcuts_, "drumMachineRowShorter",
                                         juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys::altModifier, 0));
    const auto longer = shortcutHintFor(shortcuts_, "drumMachineRowLonger",
                                        juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::altModifier, 0));
    return formatShortcutHint("Drag to change how long this drum's pattern is",
                              shorter.isNotEmpty() && longer.isNotEmpty() ? shorter + " / " + longer : juce::String());
}

} // namespace synth::ui
