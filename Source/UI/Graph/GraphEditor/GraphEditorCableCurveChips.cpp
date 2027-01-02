#include "GraphEditorCableCurveChips.h"
#include "UI/Theme/ControlEdge.h"

#include <algorithm>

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
constexpr float kKnobGrab = 15.0f; // GraphEditor::getAttenuverterNodeAt: a press within this of a midpoint is the knob
constexpr float kGapFromKnob = 16.0f; // one px clear of the grab radius
constexpr float kChipGap = 2.0f;      // between two chips

bool touchesKnob(const juce::Rectangle<float>& r, juce::Point<float> knob) {
    const float dx = juce::jmax(r.getX() - knob.x, 0.0f, knob.x - r.getRight());
    const float dy = juce::jmax(r.getY() - knob.y, 0.0f, knob.y - r.getBottom());
    return dx * dx + dy * dy < kKnobGrab * kKnobGrab;
}

// The spots a chip may take around its knob, nearest first: its starting spot to the right, then left, above, below,
// then those stepped further away. Always the same order for the same knob, so a chip keeps its place until a
// neighbour comes near.
std::vector<juce::Rectangle<float>> candidatesAround(juce::Point<float> mid) {
    const float w = (float)ModCurveChip::kWidth, h = (float)ModCurveChip::kHeight;
    const juce::Rectangle<float> right(mid.x + kGapFromKnob, mid.y - h * 0.5f, w, h);
    const auto left = right.withX(mid.x - kGapFromKnob - w);
    std::vector<juce::Rectangle<float>> out{right,
                                            left,
                                            {mid.x - w * 0.5f, mid.y - kGapFromKnob - h, w, h},
                                            {mid.x - w * 0.5f, mid.y + kGapFromKnob, w, h}};
    for (int k = 1; k <= 8; ++k)
        for (const float sign : {1.0f, -1.0f}) {
            const float down = sign * (float)k * (h + kChipGap), across = sign * (float)k * (w + kChipGap);
            out.push_back(right.translated(0.0f, down));
            out.push_back(left.translated(0.0f, down));
            out.push_back(right.translated(across, 0.0f));
            out.push_back(left.translated(across, 0.0f));
        }
    return out;
}
} // namespace

juce::Rectangle<float> chipRect(const graph_editor_types::VisibleCable& cable) {
    const auto mid = (cable.p1 + cable.p2) / 2.0f;
    return {mid.x + kGapFromKnob, mid.y - (float)ModCurveChip::kHeight * 0.5f, (float)ModCurveChip::kWidth,
            (float)ModCurveChip::kHeight};
}

ChipLayout layout(const std::vector<graph_editor_types::VisibleCable>& cables,
                  const std::vector<juce::Rectangle<int>>& cards) {
    using Kind = graph_editor_types::VisibleCable::Kind;
    std::vector<const graph_editor_types::VisibleCable*> chains;
    for (const auto& cable : cables)
        if (cable.kind == Kind::AttenuverterChain)
            chains.push_back(&cable);
    // Left to right, then top to bottom: the same order whichever order the cables came in.
    std::sort(chains.begin(), chains.end(), [](const auto* a, const auto* b) {
        const auto ma = (a->p1 + a->p2) / 2.0f, mb = (b->p1 + b->p2) / 2.0f;
        if (ma.x != mb.x)
            return ma.x < mb.x;
        if (ma.y != mb.y)
            return ma.y < mb.y;
        return a->id.attenUid < b->id.attenUid;
    });
    ChipLayout placed;
    placed.reserve(chains.size());
    for (const auto* cable : chains) {
        const auto mid = (cable->p1 + cable->p2) / 2.0f;
        auto free = [&](const juce::Rectangle<float>& r) {
            for (const auto* other : chains)
                if (other != cable && touchesKnob(r, (other->p1 + other->p2) / 2.0f))
                    return false;
            for (const auto& [uid, rect] : placed)
                if (r.expanded(kChipGap * 0.5f).intersects(rect.expanded(kChipGap * 0.5f)))
                    return false;
            for (const auto& card : cards)
                if (r.intersects(card.toFloat()))
                    return false;
            return !touchesKnob(r, mid);
        };
        const auto spots = candidatesAround(mid);
        auto chosen = spots.front();
        for (const auto& spot : spots)
            if (free(spot)) {
                chosen = spot;
                break;
            }
        placed.emplace_back(cable->id.attenUid, chosen);
    }
    return placed;
}

ChipLayout layoutFor(GraphEditor& editor) {
    std::vector<juce::Rectangle<int>> cards;
    for (auto* comp : editor.getModuleComponents())
        if (comp != nullptr && comp->isVisible())
            cards.push_back(comp->getBounds());
    return layout(editor.buildVisibleCables(), cards);
}

juce::Rectangle<float> rectOf(const ChipLayout& chips, uint32_t attenUid) {
    for (const auto& [uid, rect] : chips)
        if (uid == attenUid)
            return rect;
    return {};
}

void paint(juce::Graphics& g, GraphEditor& editor, const graph_editor_types::VisibleCable& cable,
           const ChipLayout& chips) {
    if (!editor.showCurvesOnCables || cable.kind != graph_editor_types::VisibleCable::Kind::AttenuverterChain)
        return;
    ModCurveEditTarget target(editor, juce::AudioProcessorGraph::NodeID{cable.id.attenUid});
    const auto curve = target.read().value_or(synth::ModCurve::linear());
    glyph_morph::observe(target.identity(), curve); // idempotent: the paint is where the chip first sees a change
    const auto& colors = synth::theme::themeOf(editor).colors;
    const auto rect = rectOf(chips, cable.id.attenUid);
    if (rect.isEmpty())
        return;
    const bool bent = !curve.isLinear();
    g.setColour(colors.surface);
    g.fillRoundedRectangle(rect, 4.0f);
    g.setColour(bent ? colors.accent : synth::theme::controlEdge(colors, colors.surface));
    g.drawRoundedRectangle(rect.reduced(0.5f), 4.0f, bent ? 1.5f : 1.0f);
    paintGlyphLevels(g, rect.reduced(5.0f, 4.0f), glyph_morph::drawn(target.identity()),
                     bent ? colors.accent : colors.textMuted);
}

// The chip is painted with the cables (inside the static layer's picture), so the editor's tick repaints just the
// chip's rectangle while its morph runs: a repaint of its own area that changes no cable, so the memo stays.
void repaintMorphing(GraphEditor& editor, juce::Component& canvas) {
    if (!editor.showCurvesOnCables || !glyph_morph::anyNeedsFrame())
        return;
    const auto& cables = editor.buildVisibleCables();
    const auto chips = layoutFor(editor);
    for (const auto& cable : cables)
        if (cable.kind == graph_editor_types::VisibleCable::Kind::AttenuverterChain &&
            glyph_morph::needsFrame(
                ModCurveEditTarget::identityOf(juce::AudioProcessorGraph::NodeID{cable.id.attenUid})))
            canvas.repaint(rectOf(chips, cable.id.attenUid).expanded(2.0f).getSmallestIntegerContainer());
}

juce::AudioProcessorGraph::NodeID chipAt(GraphEditor& editor, juce::Point<float> canvasPos) {
    if (!editor.showCurvesOnCables)
        return {};
    for (const auto& [uid, rect] : layoutFor(editor))
        if (rect.contains(canvasPos))
            return juce::AudioProcessorGraph::NodeID{uid};
    return {};
}

bool press(GraphEditor& editor, juce::Component& canvas, juce::Point<float> canvasPos) {
    const auto atten = chipAt(editor, canvasPos);
    if (atten.uid == 0)
        return false;
    const auto rect = rectOf(layoutFor(editor), atten.uid);
    toggleModCurvePopover(editor, atten, editor, canvas.localAreaToGlobal(rect.toNearestInt()), true);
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
    return formatShortcutHint("Patch canvas - drag modules here to build your patch",
                              "Swipe or scroll to pan | Pinch or " + platformCommandKeyName() +
                                  "+scroll to zoom | Drag to pan | " + platformCommandKeyName() +
                                  "+drag to select | Double-click mod knob to remove");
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
