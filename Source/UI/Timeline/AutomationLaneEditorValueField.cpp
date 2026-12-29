// AutomationLaneEditor -- the typed value: one point beside itself (Return, the point menu, its value label) or one or
// several points from a lane header. The class is declared in AutomationLaneEditor.h.

#include "AutomationLaneEditor.h"
#include "AutomationLanes/PointSelection/LaneTypedValue.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

// The one value box's content for `beats` (ascending). Several points: "+500" or "-500" moves them all by that; a
// plain value sets the first and moves the rest by the same amount. Each point stays in range, in one undo step. Text
// left as it was is not an edit, so a value shown rounded is never written back.
std::optional<LaneTypedEdit> AutomationLaneEditor::beginTypedEdit(std::vector<double> beats) {
    const auto picked = typedPoints(beats);
    if (beats.empty() || picked.size() != beats.size())
        return std::nullopt;
    const auto label = laneLabel ? laneLabel() : juce::String();
    const auto lane = label.isNotEmpty() ? label : juce::String("automation");

    LaneTypedEdit edit;
    edit.text = valueText(picked.front().value);
    edit.name = beats.size() == 1 ? "Value of " + lane + " point"
                                  : "Value of " + juce::String((int)beats.size()) + " " + lane + " points";
    const auto shown = edit.text;
    // The box can live in a lane header or modulator row, which outlives a rebuilt editor.
    const juce::Component::SafePointer<AutomationLaneEditor> safe(this);
    edit.parse = [safe, beats, shown](const juce::String& text) -> std::optional<double> {
        if (safe == nullptr)
            return std::nullopt;
        if (text.trim() == shown.trim())
            return 0.0;
        if (!text.containsAnyOf("0123456789"))
            return std::nullopt;
        if (beats.size() > 1)
            if (const auto delta = safe->typedDelta(text))
                return delta;
        return safe->parseTypedValue(text);
    };
    edit.commit = [safe, beats, shown](const juce::String& text) {
        if (safe != nullptr && text.trim() != shown.trim())
            safe->commitTypedText(beats, text);
    };
    return edit;
}

std::vector<LaneBreakpoint> AutomationLaneEditor::typedPoints(const std::vector<double>& beats) const {
    std::vector<LaneBreakpoint> picked;
    if (const auto* points = lanePoints())
        for (const auto& p : *points)
            if (std::find(beats.begin(), beats.end(), p.beat) != beats.end())
                picked.push_back(p);
    return picked;
}

std::optional<double> AutomationLaneEditor::typedDelta(const juce::String& text) const {
    const auto* lane = doc_ != nullptr ? doc_->getLane(laneId_) : nullptr;
    if (lane == nullptr)
        return std::nullopt;
    return relativeDelta(text, (double)lane->range.minValue, (double)lane->range.maxValue,
                         textToValue ? textToValue : LaneTextToValue(PointValueField::parseNumber));
}

// Writes the typed text to the points at `beats`: only their values change, and the dots ease to them. Nothing is
// written when a point has gone or no value changes.
void AutomationLaneEditor::commitTypedText(const std::vector<double>& beats, const juce::String& text) {
    const auto before = typedPoints(beats);
    const auto* lane = doc_ != nullptr ? doc_->getLane(laneId_) : nullptr;
    if (lane == nullptr || beats.empty() || before.size() != beats.size() || !text.containsAnyOf("0123456789"))
        return;
    std::optional<double> delta;
    if (before.size() > 1)
        delta = typedDelta(text);
    if (!delta.has_value()) {
        const auto value = parseTypedValue(text);
        if (!value.has_value())
            return;
        delta = *value - before.front().value;
    }
    const auto after = movePoints(before, 0.0, *delta, (double)lane->range.minValue, (double)lane->range.maxValue);
    bool changed = false;
    for (std::size_t i = 0; i < before.size(); ++i)
        changed = changed || after[i].value != before[i].value;
    if (changed && commitPointEdit(editTarget(), beats, after))
        easeMovedPoints(before, after, beats, beats);
}

// Opens beside the point at `beat`, or centred on `centre` (its value label), with the value text selected. The bubble
// steps aside while the box is open (see showBubbleAt).
bool AutomationLaneEditor::openValueField(double beat, std::optional<juce::Point<int>> centre) {
    const auto edit = beginTypedEdit({beat});
    if (!edit.has_value())
        return false;
    const auto picked = typedPoints({beat});
    valueFieldBeat_ = beat;
    valueField_.parse = edit->parse;
    valueField_.onCommit = [this, commit = edit->commit](double) { commit(valueField_.getText()); };
    bubble_.hide();
    bubbleBeat_.reset();
    setBubbleHover(false);
    const juce::Point<float> at{(float)viewState_.beatToX(beat), (float)valueToY(picked.front().value)};
    if (centre.has_value())
        valueField_.openCentred(*centre, edit->text, edit->name);
    else
        valueField_.open(at, edit->text, edit->name);
    return true;
}

// Return with the keyboard cursor on a point.
bool AutomationLaneEditor::openValueFieldOnCursor() {
    const auto cursor = selection_.getCursor();
    return cursor.has_value() && openValueField(*cursor);
}

// Text that is not a number is refused before any parser sees it: a parameter's own text-to-value turns "abc" into 0.
// The result is clamped, so typing past the range lands on the end of it.
std::optional<double> AutomationLaneEditor::parseTypedValue(const juce::String& text) const {
    if (!text.containsAnyOf("0123456789"))
        return std::nullopt;
    const auto value = textToValue ? textToValue(text) : PointValueField::parseNumber(text);
    if (!value.has_value() || !std::isfinite(*value))
        return std::nullopt;
    return clampValue(*value);
}

// A point that was removed (undo, another editor) leaves nothing to type into.
void AutomationLaneEditor::closeValueFieldIfPointGone() {
    if (!valueField_.isOpen() || !valueFieldBeat_.has_value())
        return;
    const auto* points = lanePoints();
    if (points != nullptr)
        for (const auto& p : *points)
            if (p.beat == *valueFieldBeat_)
                return;
    valueField_.close(false);
}

} // namespace synth::ui
