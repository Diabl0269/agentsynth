// MorphHostRigs.h -- every view that pairs a morph map with a curve (the Filter's and the LFO's card, and the shape
// window of each), behind one interface, so a rule of theirs is tested once for all. A new view joins morphHosts().
#pragma once

#include "../../Graph/ModuleComponent/ModuleComponentTestFixture.h"
#include "../CurveEditor/CurveEditorTestHelpers.h"
#include "Modules/LFOModule.h"
#include "ShapeEditorTestHelpers.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"
#include "UI/ModuleViews/ShapeEditor/LfoShapesAdapter.h"
#include "UI/ModuleViews/ShapeEditor/ShapeDropCurve.h"
#include "UI/ModuleViews/ShapeEditor/ShapeListEditor.h"
#include <functional>

namespace synth::ui::test {

/** A module in a real graph with its card, on the Custom type, holding three different shapes. */
struct MorphHost {
    AudioEngine engine;
    GraphEditor editor{engine};
    AppUndoManager undo;
    juce::AudioProcessorGraph::Node::Ptr node;
    std::unique_ptr<ModuleComponent> card;
    std::shared_ptr<ShapeListAdapter> adapter;
    std::unique_ptr<ShapeListEditor> window; ///< null for a card

    virtual ~MorphHost() {
        window.reset();
        card.reset();
    }

    MorphShapesCard& morph() { return *card->getMorphCard(); }
    MorphMap& map() { return window != nullptr ? (MorphMap&)window->getMap() : (MorphMap&)morph().getMap(); }
    ShapeMapController& controller() { return window != nullptr ? window->getController() : morph().getController(); }
    CurveEditorComponent& curve() {
        if (window != nullptr)
            return window->getCurveEditor();
        if (morph().isCurveViewShown())
            return morph().getCurveView();
        for (auto* child : card->getChildren())
            if (auto* c = dynamic_cast<CurveEditorComponent*>(child))
                if (c != &morph().getCurveView())
                    return *c;
        return morph().getCurveView();
    }
    /** What the view's own timer does, and the display frame after it: once the ring moves, frames follow it. */
    void tick() {
        if (window != nullptr)
            window->pollForTest();
        else
            card->timerCallback();
        controller().getFollowPump().frameForTest();
    }
    void setParam(const char* id, float value) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(node->getProcessor(), id));
        ASSERT_NE(p, nullptr) << id;
        p->setValueNotifyingHost(p->convertTo0to1(value));
    }
    void moveRing(float x, float y) {
        setParam("morphX", x);
        setParam("morphY", y);
        tick();
    }
    void click(juce::Point<float> at) {
        map().mouseDown(curveLeftClick(map(), at));
        map().mouseUp(curveLeftClick(map(), at));
    }
    void clickDot(int index) { click(map().getDotCentre(index)); }
    void clickRing() { click(map().getCursorCentre()); }
};

/** The LFO or the Filter, seen on its card or in its shape window, with the ring selected. */
std::unique_ptr<MorphHost> makeMorphHost(bool lfo, bool window);

struct MorphHostEntry {
    const char* name;
    const char* source; ///< the file under Source/UI that owns the map
    std::function<std::unique_ptr<MorphHost>()> make;
};

inline std::vector<MorphHostEntry> morphHosts() {
    const char* card = "Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h";
    const char* window = "ModuleViews/ShapeEditor/ShapeListEditor.h";
    return {{"LFO card", card, [] { return makeMorphHost(true, false); }},
            {"Filter card", card, [] { return makeMorphHost(false, false); }},
            {"LFO shape window", window, [] { return makeMorphHost(true, true); }},
            {"Filter shape window", window, [] { return makeMorphHost(false, true); }}};
}

} // namespace synth::ui::test
