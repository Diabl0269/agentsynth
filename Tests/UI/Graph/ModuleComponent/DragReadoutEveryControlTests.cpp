// The guard for the bug kind "a readout the knobs have and a sibling control lacks": every control on a module card
// that is dragged with a press shows the value it is setting while it is pressed. The cards are built for every module
// type (the Filter and the LFO also in their Custom type, which draws the morph map), the component tree is walked for
// the press-draggable controls (faders and knobs, the XY pad, the morph map's sliders, cursor and dots), each is
// pressed and a readout must be on screen with a value in it. A fader or knob paints its value in its own text box,
// which a press leaves showing; the XY pad paints both values under its plot; the morph map shows its readout box.
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../ModuleViews/ShapeEditor/ShapeEditorTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponentTestFixture.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/ModuleBase.h"
#include "TestMode/TestModeInput.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardWidgets/CardXYPad.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include <map>
#include <set>

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

class DragReadoutGuard : public NeedsDisplayTest {};

// Module types with no card to press (graph plumbing).
const std::set<juce::String> kNoCard = {"Macros",         "Macro In",    "Macro Out",     "Macro Midi In",
                                        "Macro Midi Out", "Audio Input", "Audio Output",  "Midi Input",
                                        "MIDI Keyboard",  "Poly MIDI",   "External MIDI", "Track In",
                                        "Track Audio",    "Rec Tap",     "Hosted Plugin"};

// Shrink-only: a draggable control that shows no value while pressed, with the reason. Never add to it: a new control
// shows its value (give it a text box or a readout). An entry whose control now shows one fails, so it leaves.
const std::map<juce::String, juce::String>& noReadoutBaseline() {
    static const std::map<juce::String, juce::String> baseline = {
        {"Attenuverter / Amount", "the cable's midpoint knob has no text box; the amount shows in the port panel"},
        {"Mod Slot / Amount", "the slot's amount knob has no text box; the amount shows in the port panel"},
    };
    return baseline;
}

void collect(juce::Component& parent, std::vector<juce::Component*>& out) {
    for (auto* child : parent.getChildren()) {
        if (!child->isShowing())
            continue;
        if (dynamic_cast<juce::Slider*>(child) != nullptr || dynamic_cast<CardXYPad*>(child) != nullptr ||
            dynamic_cast<MorphMap*>(child) != nullptr)
            out.push_back(child);
        collect(*child, out);
    }
}

// The value text a slider shows in its own box (the label child juce::Slider keeps), empty when it shows none.
juce::String sliderValueText(juce::Slider& slider) {
    for (auto* child : slider.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr && label->isShowing())
            return label->getText();
    return {};
}

bool press(juce::Component& target, juce::Point<float> at, bool down) {
    juce::String error;
    const bool ok = synth::testmode::sendMouse({&target, at.roundToInt(), {}, down}, error);
    EXPECT_TRUE(ok) << error;
    return ok;
}

// Presses each of the morph map's draggable parts and expects its readout to show a value.
void checkMorphMap(MorphMap& map, const juce::String& where) {
    struct Part {
        const char* name;
        juce::Point<float> at;
    };
    std::vector<Part> parts = {{"X slider", map.getStripBounds(MorphMap::Axis::X).getCentre()},
                               {"Y slider", map.getStripBounds(MorphMap::Axis::Y).getCentre()},
                               {"cursor", map.getCursorCentre()}};
    if (map.getNumDots() > 0)
        parts.push_back({"dot", map.getDotCentre(0)});
    for (const auto& part : parts) {
        if (!press(map, part.at, true))
            continue;
        const auto text = map.getDragReadoutText();
        EXPECT_TRUE(text.containsAnyOf("0123456789") && map.getDragReadoutAlpha() > 0.0f)
            << where << " / morph map " << part.name << ": no value readout while pressed (shows '" << text << "')";
        press(map, part.at, false);
    }
}

} // namespace

TEST_F(DragReadoutGuard, EveryDraggableCardControlShowsItsValueWhileDragged) {
    const bool previousOrder = juce::ComponentPeer::ignoreWindowOrderForHitTests;
    juce::ComponentPeer::ignoreWindowOrderForHitTests = true;
    const auto previousMode = animationMode();
    setAnimationMode(AnimationMode::off);

    struct Variant {
        juce::String type;
        bool custom;
    };
    std::vector<Variant> variants;
    for (const auto& typeName : synth::AIStateMapper::moduleFactoryTypeNames())
        if (kNoCard.count(typeName) == 0)
            variants.push_back({typeName, false});
    variants.push_back({"Filter", true});
    variants.push_back({"LFO", true});

    std::set<juce::String> seenBaseline;
    int controls = 0, morphMaps = 0, xyPads = 0;
    for (const auto& variant : variants) {
        AudioEngine engine;
        engine.initialise();
        engine.getGraph().clear();
        GraphEditor editor(engine);
        AppUndoManager undo;
        auto node = engine.getGraph().addNode(synth::AIStateMapper::createModule(variant.type));
        auto* mod = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
        if (mod == nullptr)
            continue;
        if (variant.custom) {
            if (auto* filter = dynamic_cast<FilterModule*>(mod))
                *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(filter, "filterType")) =
                    FilterModule::kCustomTypeIndex;
            else if (auto* lfo = dynamic_cast<LFOModule*>(mod)) {
                synth::LfoCustomShapes list;
                for (int i = 0; i < 3; ++i)
                    list.shapes.push_back({"s" + juce::String(i),
                                           synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle),
                                           {0.1f + 0.4f * (float)i, 0.1f + 0.4f * (float)i}});
                lfo->setCustomShapes(list);
                *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(lfo, "shape")) =
                    LFOModule::kCustomShapeIndex;
            }
        }
        ModuleComponent card(mod, node->nodeID, editor, &undo);
        card.timerCallback();
        card.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        card.setVisible(true);
        const juce::String where = variant.type + (variant.custom ? " (Custom)" : "");

        std::vector<juce::Component*> found;
        collect(card, found);
        for (auto* control : found) {
            ++controls;
            if (auto* map = dynamic_cast<MorphMap*>(control)) {
                ++morphMaps;
                checkMorphMap(*map, where);
            } else if (auto* pad = dynamic_cast<CardXYPad*>(control)) {
                ++xyPads;
                EXPECT_TRUE(pad->describe().containsAnyOf("0123456789")) << where << " / XY pad shows no values";
            } else if (auto* slider = dynamic_cast<juce::Slider*>(control)) {
                const juce::String key = where + " / " + slider->getComponentID();
                const auto centre = slider->getLocalBounds().getCentre().toFloat();
                press(*slider, centre, true);
                const bool shows = sliderValueText(*slider).isNotEmpty(); // "C" for a centred Pan has no digit
                press(*slider, centre, false);
                if (noReadoutBaseline().count(key) > 0) {
                    seenBaseline.insert(key);
                    EXPECT_FALSE(shows) << key << " now shows its value: remove it from noReadoutBaseline";
                } else {
                    EXPECT_TRUE(shows) << key << ": no value readout while pressed";
                }
            }
        }
        card.removeFromDesktop();
    }
    for (const auto& entry : noReadoutBaseline())
        EXPECT_TRUE(seenBaseline.count(entry.first) > 0) << "stale baseline entry " << entry.first;
    EXPECT_GT(controls, 50) << "the walk found almost no draggable control";
    EXPECT_GE(morphMaps, 2) << "the Filter and the LFO in Custom each draw a morph map";
    clearSyntheticPointer();
    setAnimationMode(previousMode);
    juce::ComponentPeer::ignoreWindowOrderForHitTests = previousOrder;
}
