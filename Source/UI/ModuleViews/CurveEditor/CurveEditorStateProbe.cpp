// Concern: what test mode reads from a curve editor (see CurveEditorStateProbe.h).
#include "CurveEditorStateProbe.h"

#include "CurveEditorComponent.h"
#include "TestMode/TestModeStateSource.h"

namespace synth::ui {

namespace {
class CurveEditorStateProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit CurveEditorStateProbe(const CurveEditorComponent& editor)
        : editor_(editor) {
        setComponentID("curveEditorState");
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
        setBounds(0, 0, 1, 1);
    }
    void addTestModeState(juce::DynamicObject& into) const override {
        const auto& model = editor_.getModel();
        juce::StringArray xs, ys;
        int smooth = 0;
        for (int i = 0; i < model.getNumNodes(); ++i) {
            xs.add(juce::String(model.getNode(i).x, 2));
            ys.add(juce::String(model.getNode(i).y, 2));
            smooth += model.getNode(i).smooth ? 1 : 0;
        }
        into.setProperty("points", model.getNumNodes());
        into.setProperty("smoothPoints", smooth);
        into.setProperty("selected", (int)editor_.getSelectedIndices().size());
        into.setProperty("cursor", editor_.getSelectedIndex());
        const auto order = editor_.stackOrder();
        into.setProperty("topNode", order.empty() ? -1 : order.back());
        into.setProperty("xs", xs.joinIntoString(" "));
        into.setProperty("ys", ys.joinIntoString(" "));
        // The time grid's pixel columns, so a check can tell a still axis from one that rescales.
        const auto geometry = editor_.getGeometryForTest();
        juce::StringArray grid;
        for (const double t : geometry.computeGridTicks())
            grid.add(juce::String(juce::roundToInt(geometry.xForTime(t))));
        into.setProperty("gridColumns", grid.joinIntoString(" "));
        const auto view = editor_.getView();
        into.setProperty("zoom", juce::String(view.zoom(), 2));
        into.setProperty("viewStart", juce::String(view.start, 4));
        juce::StringArray radii;
        for (const float radius : editor_.getDrawnDotRadiiForTest())
            radii.add(juce::String(radius, 1));
        into.setProperty("dotRadii", radii.joinIntoString(" "));
        // The bend handles as drawn now: how many, and each one's alpha (a handle travelling or fading reads below 1).
        juce::StringArray alphas;
        for (const auto& handle : editor_.getDrawnBendHandlesForTest())
            alphas.add(juce::String(handle.alpha, 2));
        into.setProperty("bendHandles", alphas.size());
        into.setProperty("handleAlphas", alphas.joinIntoString(" "));
        into.setProperty("readOnly", editor_.isReadOnly());
        into.setProperty("hintAlpha", juce::String(editor_.getReadOnlyHintAlpha(), 2));
        into.setProperty("blendLineAlpha", juce::String(editor_.getReferenceLineAlpha(), 2));
        into.setProperty("curveColour", editor_.getDrawnCurveColour().toDisplayString(false));
        into.setProperty("markerDotAlpha", juce::String(editor_.getMarkerDotAlpha(), 2));
    }

private:
    const CurveEditorComponent& editor_;
};
} // namespace

std::unique_ptr<juce::Component> makeCurveEditorStateProbe(const CurveEditorComponent& editor) {
    return std::make_unique<CurveEditorStateProbe>(editor);
}

} // namespace synth::ui
