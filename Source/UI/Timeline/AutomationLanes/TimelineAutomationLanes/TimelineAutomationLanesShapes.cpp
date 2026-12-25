// Concern: the Draw tool's shape and the one lane range, fanned out to the lane editors that act on them.
#include "UI/Timeline/AutomationLanes/TimelineAutomationLanes/TimelineAutomationLanes.h"

namespace synth::ui {

void TimelineAutomationLanes::setDrawShape(DrawShape shape) {
    drawShape_ = shape;
    for (auto& [id, editor] : editors_)
        editor->setDrawShape(shape);
    for (auto& [id, entry] : modulators_)
        for (auto& band : entry.bands)
            band->setDrawShape(shape);
}

void TimelineAutomationLanes::setNoiseSmooth(double smooth) {
    noiseSmooth_ = juce::jlimit(0.0, 1.0, smooth);
    for (auto& [id, editor] : editors_)
        editor->setNoiseSmooth(noiseSmooth_);
    for (auto& [id, entry] : modulators_)
        for (auto& band : entry.bands)
            band->setNoiseSmooth(noiseSmooth_);
}

void TimelineAutomationLanes::setFormula(const synth::LfoCustomWave& wave) {
    formulaWave_ = wave;
    for (auto& [id, editor] : editors_)
        editor->setFormulaWave(wave);
    for (auto& [id, entry] : modulators_)
        for (auto& band : entry.bands)
            band->setFormulaWave(wave);
}

// Every editor repaints, not just the range's: the band may have just left another lane.
void TimelineAutomationLanes::laneRangeChanged() {
    repaintEditors();
    for (auto& [id, header] : headers_)
        header->getControlStrip().refreshStates(); // Create custom LFO follows the range
    if (onLaneRangeChanged)
        onLaneRangeChanged();
}

// The editor the range was begun on, while it is still one of ours: a lane editor, or the editor of a modulator band.
// A lane id cannot find it (a band's private doc reuses the real docs' ids), so it is resolved through the owner.
// Null once the lane is folded away or deleted, or the band is rebuilt: a range on it can no longer be acted on.
AutomationLaneEditor* TimelineAutomationLanes::laneRangeEditor() const {
    auto* owner = laneRange_.getOwner();
    if (owner == nullptr)
        return nullptr;
    for (const auto& [id, editor] : editors_)
        if (editor.get() == owner)
            return editor.get();
    for (const auto& [id, entry] : modulators_)
        for (const auto& band : entry.bands)
            if (band->getEditor() == owner)
                return band->getEditor();
    return nullptr;
}

bool TimelineAutomationLanes::hasLaneRange() const { return laneRange_.hasWidth() && laneRangeEditor() != nullptr; }

bool TimelineAutomationLanes::laneRangeIsOnLane(synth::LaneId lane) const {
    const auto* editor = editorFor(lane);
    return editor != nullptr && laneRange_.isActive() && laneRange_.getOwner() == editor;
}

bool TimelineAutomationLanes::stampShapeOnLaneRange(DrawShape shape) {
    auto* editor = hasLaneRange() ? laneRangeEditor() : nullptr;
    return editor != nullptr && editor->getShapeGesture().stampOverRange(shape);
}

bool TimelineAutomationLanes::deleteLaneRangePoints() {
    auto* editor = hasLaneRange() ? laneRangeEditor() : nullptr;
    return editor != nullptr && editor->getShapeGesture().deleteRangePoints();
}

// `[` and `]` reach the timeline panel from any focus owner, not only the lane editor, so the editor that owns the
// count is found here: the one drawing a box right now, else the one whose lane (or modulator band) has the keyboard.
void TimelineAutomationLanes::stepDrawCount(const juce::KeyPress& key) {
    const auto* focused = juce::Component::getCurrentlyFocusedComponent();
    AutomationLaneEditor* live = nullptr;
    AutomationLaneEditor* focusedEditor = nullptr;
    const auto consider = [&](AutomationLaneEditor* editor, const juce::Component& owner) {
        if (editor == nullptr)
            return;
        if (live == nullptr && editor->getShapeGesture().isActive())
            live = editor;
        if (focusedEditor == nullptr && (&owner == focused || owner.isParentOf(focused)))
            focusedEditor = editor;
    };
    for (const auto& [id, editor] : editors_)
        consider(editor.get(), *editor);
    for (const auto& [id, entry] : modulators_)
        for (const auto& band : entry.bands)
            consider(band->getEditor(), *band);
    if (focusedEditor == nullptr) // the lane's header (or anything else of its row) has the keyboard
        focusedEditor = editorFor(laneOwning(focused));
    if (auto* target = live != nullptr ? live : focusedEditor)
        target->keyPressed(key);
}

} // namespace synth::ui
