#include "GraphEditorCableCurveChips.h"

#include "GraphEditor.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/FocusRing.h"
#include "UI/ModuleViews/ModCurve/ModCurveChip.h"
#include "UI/ModuleViews/ModCurve/ModCurveGlyphMorph.h"
#include "UI/ModuleViews/ModCurve/ModCurvePopover.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui::cable_curve_chips {

namespace {
constexpr float kGapFromKnob = 16.0f; // the knob's grab radius is 15
} // namespace

juce::Rectangle<float> chipRect(const graph_editor_types::VisibleCable& cable) {
    const auto mid = (cable.p1 + cable.p2) / 2.0f;
    return {mid.x + kGapFromKnob, mid.y - (float)ModCurveChip::kHeight * 0.5f, (float)ModCurveChip::kWidth,
            (float)ModCurveChip::kHeight};
}

void paint(juce::Graphics& g, GraphEditor& editor, const graph_editor_types::VisibleCable& cable) {
    if (!editor.showCurvesOnCables || cable.kind != graph_editor_types::VisibleCable::Kind::AttenuverterChain)
        return;
    ModCurveEditTarget target(editor, juce::AudioProcessorGraph::NodeID{cable.id.attenUid});
    const auto curve = target.read().value_or(synth::ModCurve::linear());
    glyph_morph::observe(target.identity(), curve); // idempotent: the paint is where the chip first sees a change
    const auto& colors = synth::theme::themeOf(editor).colors;
    const auto rect = chipRect(cable);
    const bool bent = !curve.isLinear();
    g.setColour(colors.surface);
    g.fillRoundedRectangle(rect, 4.0f);
    g.setColour(bent ? colors.accent : colors.border);
    g.drawRoundedRectangle(rect.reduced(0.5f), 4.0f, bent ? 1.5f : 1.0f);
    paintGlyphLevels(g, rect.reduced(5.0f, 4.0f), glyph_morph::drawn(target.identity()),
                     bent ? colors.accent : colors.textMuted);
}

// The chip is painted with the cables (inside the static layer's picture), so the editor's tick repaints just the
// chip's rectangle while its morph runs: a repaint of its own area that changes no cable, so the memo stays.
void repaintMorphing(GraphEditor& editor, juce::Component& canvas) {
    if (!editor.showCurvesOnCables || !glyph_morph::anyNeedsFrame())
        return;
    for (const auto& cable : editor.buildVisibleCables())
        if (cable.kind == graph_editor_types::VisibleCable::Kind::AttenuverterChain &&
            glyph_morph::needsFrame(
                ModCurveEditTarget::identityOf(juce::AudioProcessorGraph::NodeID{cable.id.attenUid})))
            canvas.repaint(chipRect(cable).expanded(2.0f).getSmallestIntegerContainer());
}

juce::AudioProcessorGraph::NodeID chipAt(GraphEditor& editor, juce::Point<float> canvasPos) {
    if (!editor.showCurvesOnCables)
        return {};
    for (const auto& cable : editor.buildVisibleCables())
        if (cable.kind == graph_editor_types::VisibleCable::Kind::AttenuverterChain &&
            chipRect(cable).contains(canvasPos))
            return juce::AudioProcessorGraph::NodeID{cable.id.attenUid};
    return {};
}

bool press(GraphEditor& editor, juce::Component& canvas, juce::Point<float> canvasPos) {
    const auto atten = chipAt(editor, canvasPos);
    if (atten.uid == 0)
        return false;
    for (const auto& cable : editor.buildVisibleCables())
        if (cable.id.attenUid == atten.uid) {
            const auto screen = canvas.localAreaToGlobal(chipRect(cable).toNearestInt());
            toggleModCurvePopover(editor, atten, editor, screen, true);
            break;
        }
    return true;
}

PolyBadgeLabel polyBadgeFor(const graph_editor_types::VisibleCable& cable) {
    PolyBadgeLabel label;
    label.text = "x" + juce::String(cable.voiceCount);
    label.width =
        (float)(int)juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(11.0f)), label.text) + 8.0f;
    return label;
}

juce::String canvasHintTooltip() {
    return formatShortcutHint(
        "Patch canvas - drag modules here to build your patch",
        "Swipe or scroll to pan | Pinch or " + platformCommandKeyName() +
            "+scroll to zoom | Drag to pan | Shift+drag to select | Double-click mod knob to remove");
}

juce::String tooltipAt(GraphEditor& editor, juce::Point<float> canvasPos) {
    if (chipAt(editor, canvasPos).uid != 0)
        return "Modulation curve: bends how much of the source reaches the target. Click to edit the curve.";
    std::vector<juce::Rectangle<int>> cards;
    for (auto* comp : editor.getModuleComponents())
        if (comp != nullptr && comp->isVisible())
            cards.push_back(comp->getBounds());
    for (const auto& cable : editor.buildVisibleCables())
        if (cable.isPolyBus && cable.voiceCount > 1 &&
            polyBadgeRect(cable, polyBadgeFor(cable).width, cards).contains(canvasPos))
            return "Poly bus: " + juce::String(cable.voiceCount) +
                   " voices travel on this one cable, one per note that can sound at once";
    return canvasHintTooltip();
}

std::optional<juce::Rectangle<float>> polyBadgeRectIfClear(const graph_editor_types::VisibleCable& cable, float width,
                                                           const std::vector<juce::Rectangle<int>>& cards) {
    constexpr float kHeight = 16.0f, kBeside = 5.0f, kStep = 0.03f;
    const auto mid = (cable.p1 + cable.p2) / 2.0f;
    const juce::Rectangle<float> atMid((float)((int)mid.x + (int)kBeside), mid.y - kHeight * 0.5f, width, kHeight);
    auto covered = [&](const juce::Rectangle<float>& r) {
        for (const auto& card : cards)
            if (r.intersects(card.toFloat()))
                return true;
        return false;
    };
    if (!covered(atMid))
        return atMid;
    const auto wire = GraphEditor::buildCablePath(cable.p1, cable.p2);
    const float length = wire.getLength();
    for (int k = 1; k * kStep < 0.5f; ++k)
        for (const float t : {0.5f + (float)k * kStep, 0.5f - (float)k * kStep}) {
            const auto at = wire.getPointAlongPath(length * t);
            const juce::Rectangle<float> r(at.x + kBeside, at.y - kHeight * 0.5f, width, kHeight);
            if (!covered(r))
                return r;
        }
    return std::nullopt;
}

juce::Rectangle<float> polyBadgeRect(const graph_editor_types::VisibleCable& cable, float width,
                                     const std::vector<juce::Rectangle<int>>& cards) {
    if (const auto clear = polyBadgeRectIfClear(cable, width, cards))
        return *clear;
    const auto mid = (cable.p1 + cable.p2) / 2.0f;
    return {(float)((int)mid.x + 5), mid.y - 8.0f, width, 16.0f}; // beside the midpoint, as polyBadgeRectIfClear tries
}

} // namespace synth::ui::cable_curve_chips
