// Registry-wide sweep: every rotary knob on every module card must accept a dropped
// modulation cable. The bug this guards against: OscillatorModule's Level/Waveform/.../Pan
// targets had no paramId (falling back to fragile jack-label/knob-name string matching) and its
// Unison/Detune knobs had no CV jack -- and no test iterated the WHOLE module factory, so a new
// module (or a new knob on an old one) could ship the same gap silently. This test builds a real
// ModuleComponent card for every module the factory can create and checks, per
// docs/modules/modulation.md#every-continuous-parameter-is-a-target:
//   (a) every declared ModulationTarget resolves to a bound knob (sliderIndexForModTarget >= 0);
//   (b) every visible rotary knob bound to a Float/Int parameter has a ModulationTarget pointing
//       at it (the inverse direction -- a knob with no jack at all).
//
// Legitimate exclusions are the explicit, commented kSkippedModuleTypes below -- never silent.

#include "ModuleComponentTestFixture.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/ModuleBase.h"
#include "Modules/ThresholdMeterSource.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"

#include "../../Layout/NativeWindowTestGuard.h"
#include "../../ModuleViews/ShapeEditor/ShapeEditorTestHelpers.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "TestMode/TestModeInput.h"
#include "UI/Graph/CardWidgets/CardXYPad.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace {

// Module factory type names this sweep does not apply to, each with the reason it is not a gap.
const std::set<juce::String> kSkippedModuleTypes = {
    // A/B are signal inputs, not parameter-CV mod targets -- MathModule.h's own comment on
    // getModulationTargets documents the convention this test would otherwise contradict.
    "Math",
    // Port widgets / graph plumbing with no ModuleComponent knobs at all.
    "Macros",
    "Macro In",
    "Macro Out",
    "Macro Midi In",
    "Macro Midi Out",
    "Macro Snapshots",
    "Audio Input",
    "Audio Output",
    "Midi Input",
    "MIDI Keyboard",
    "Poly MIDI",
    "External MIDI",
    "Track In",
    "Track Audio",
    "Rec Tap",
    // Third-party plugin parameters live on the inner AudioPluginInstance and are automated via
    // dedicated "Add lane..." UI, never a ModuleComponent knob -- docs/modules/modulation.md's
    // "Hosted plugin parameters as automation lanes" section.
    "Hosted Plugin",
    // The pattern lives in the step grid, and the knobs on the card (Transpose, Gate, Velocity, Chance) are read per
    // step by the sequencer's own clock: no continuous input for a modulation cable to reach.
    "Sequencer",
    "Poly Sequencer",
    // Mixer-panel gain stages (Master/bus/channel gain). Adding CV
    // jacks to these is out of scope for this sweep: ChannelStripModule's channel layout is
    // frozen-once-set with fixed send legs on raw ch8-15 (Source/Modules/CLAUDE.md), so a CV jack
    // there needs its own careful channel-map change, not a drive-by fix here.
    "Master",
    "Channel Strip",
};

bool isContinuousParam(const juce::RangedAudioParameter* param) {
    return dynamic_cast<const juce::AudioParameterFloat*>(param) != nullptr ||
           dynamic_cast<const juce::AudioParameterInt*>(param) != nullptr;
}

// Oscillator knobs with no CV input: Phase and Rand are read once, when a note starts, so a continuous input would
// have nothing to modulate.
const std::set<juce::String> kOscillatorKnobsWithoutJack = {"Phase", "Rand"};

// Every visible rotary knob's componentID, when it is bound to a Float/Int parameter. Choice/Bool knobs (waveform
// pickers, on/off toggles) are excluded by TYPE, not by an allow-list guess. No module has a known gap (Sampler
// "rootNote" is covered), so there is no per-module deferred-gap escape hatch left to check against.
std::set<juce::String> continuousKnobParamNames(const ModuleBase& mb, ModuleComponent& card) {
    std::set<juce::String> names;
    for (auto* child : card.getChildren()) {
        auto* slider = dynamic_cast<juce::Slider*>(child);
        if (slider == nullptr || slider->getSliderStyle() != juce::Slider::RotaryHorizontalVerticalDrag)
            continue;
        const auto id = slider->getComponentID();
        for (auto* p : mb.getParameters()) {
            auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(p);
            if (ranged != nullptr && ranged->getName(100) == id && isContinuousParam(ranged)) {
                names.insert(id);
                break;
            }
        }
    }
    return names;
}

// Sets every "Poly" bool parameter on the module (Oscillator/ADSR/Filter/Noise all name theirs
// this way) so the sweep also covers the poly channel-set variant of getModulationTargets().
void setPolyIfPresent(ModuleBase& mb, bool poly) {
    for (auto* p : mb.getParameters())
        if (auto* boolParam = dynamic_cast<juce::AudioParameterBool*>(p))
            if (boolParam->name == "Poly")
                *boolParam = poly;
}

// A target check (a) must not require a bound knob for -- not a gap, just nothing a rotary Slider
// could ever represent:
//   - The target names NO parameter at all (`parameterForModTarget` returns null) -- a bare CV
//     jack such as Oscillator's Pitch, which is consumed directly in processBlock and was never
//     going to grow a knob (ModulationTarget's own doc comment: "Left empty for a jack with no
//     knob"). Nothing to drop ON in the first place, so there is no ring to fail to find.
//   - The bound parameter is Choice or Bool (e.g. Oscillator's Waveform) -- rendered as a combo
//     box / toggle by createControls()'s generic loop, never a rotary Slider, so
//     sliderIndexForModTarget can never resolve one. Per docs/modules/modulation.md, only
//     CONTINUOUS (Float/Int) parameters are covered by "every continuous parameter is a target";
//     Waveform predates that rule and is an accepted legacy exception, not something this sweep
//     re-litigates.
//   - The bound parameter is a `ThresholdMeterSource`'s own threshold id (ADSR "gateThreshold",
//     Comparator/Sample & Hold "trigThreshold") EXCEPT Sample & Hold's, which alone keeps its
//     generic slider -- CardBodyPlan.cpp's isEditedElsewhere skips building one for
//     the rest, because the value lives inside ThresholdControlComponent instead; that widget's
//     own drop anchor is what getModTargetPortForPoint special-cases already.
//
// ADSR's three Curve amounts (attackCurve/decayCurve/releaseCurve) need no entry here at
// all: they are edited only via the envelope graph's bend handles, have no CV jack (a jack with
// no knob to land on is exactly the visible-truncated-gutter-jack shape knob-binding removes --
// see docs/modules/modulation.md), and so are never declared as ModulationTargets in the first
// place -- check (a) below never iterates them. Check (b) also can't false-positive on them:
// isEditedElsewhere (CardBodyPlan.cpp) means they never get a rotary Slider component either, so
// continuousKnobParamNames() never picks them up.
bool targetHasNoGenericKnobByDesign(const ModuleBase& mb, const ModulationTarget& target) {
    const auto* param = mb.parameterForModTarget(target);
    if (param == nullptr)
        return true;
    // The Drum Kit's group knobs (kickTune, closedDecay ...) are edited by the AI and by automation: the card shows the
    // pads' knobs instead, so a group cable has no knob on the card to ring. Its Level is the card's one generic knob.
    if (mb.getModuleType() == ModuleType::DrumKit && param->paramID != "level")
        return true;
    // The Parametric EQ card has one selected-band row, not a knob per band: its cables to the other bands anchor to
    // their strip chips (ModuleComponentEqBandRowTests).
    if (mb.getModuleType() == ModuleType::ParametricEQ && param->paramID.startsWith("band"))
        return true;
    if (!isContinuousParam(param))
        return true;
    if (auto* threshold = dynamic_cast<const ThresholdMeterSource*>(&mb))
        if (mb.getModuleType() != ModuleType::SampleHold && param->paramID == threshold->getThresholdParamID())
            return true;
    return false;
}

// Card sections a choice shows only in one mode (the Filter's Custom knobs, shown while filterType is
// "Custom"; the LFO's Morph knobs, shown while shape is "Custom"): the sweep runs once per listed choice as well as at
// the default, and a knob that exists but is hidden in the current mode is checked in the pass where its mode is on
// instead.
const std::map<juce::String, std::pair<juce::String, juce::String>> kModeChoices = {
    {"Filter", {"filterType", "Custom"}},
    {"LFO", {"shape", "Custom"}},
    {"Sampler", {"playMode", "Instrument"}},
};

// Types whose modes each hide knobs the other modes show: the sweep skips a hidden knob in every pass, since the
// pass where its mode is on checks it.
const std::set<juce::String> kModesHideKnobs = {"Sampler"};

void setChoiceByName(ModuleBase& mb, const juce::String& paramId, const juce::String& choiceName) {
    for (auto* p : mb.getParameters())
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(p); c != nullptr && c->paramID == paramId)
            *c = c->choices.indexOf(choiceName);
}

bool knobHiddenInThisMode(const ModuleBase& mb, ModuleComponent& card, const ModulationTarget& target) {
    const auto* param = mb.parameterForModTarget(target);
    if (param == nullptr)
        return false;
    for (auto* child : card.getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(child))
            if (slider->getComponentID() == param->getName(100))
                return !slider->isVisible();
    return false;
}

// Whether a cable dropped on `target` finds a knob to ring (the morph map's sliders never take one: the Morph X / Y
// knobs show in every state). A knob on a tab that is not shown has no ring, so each tab is shown in turn.
bool landsOnAKnob(ModuleComponent& card, const ModulationTarget& target) {
    const auto lands = [&] { return card.sliderIndexForModTarget(target) >= 0; };
    if (lands())
        return true;
    auto* body = card.getCardBody();
    if (body == nullptr)
        return false;
    const auto& groups = body->getPlan().tabGroups;
    for (int g = 0; g < (int)groups.size(); ++g)
        for (int tab = 0; tab < (int)groups[(size_t)g].sections.size(); ++tab) {
            body->selectTab(g, tab);
            if (lands())
                return true;
        }
    return false;
}

bool hasPolyParameter(const ModuleBase& mb) {
    for (auto* p : mb.getParameters())
        if (auto* boolParam = dynamic_cast<const juce::AudioParameterBool*>(p))
            if (boolParam->name == "Poly")
                return true;
    return false;
}

} // namespace

TEST_F(ModuleComponentTest, EveryModuleTypeKnobAcceptsADroppedModulationCable) {
    for (const auto& typeName : synth::AIStateMapper::moduleFactoryTypeNames()) {
        if (kSkippedModuleTypes.count(typeName) > 0)
            continue;

        // One processor, reused across every voice mode this type has: safe now that
        // ModuleComponent::detachFromProcessor() correctly removes its own parameter listener
        // even for a card built directly on a processor that was never added to a graph, which is
        // exactly this test's construction below (the dangling-listener
        // use-after-free is fixed -- see ModuleComponentLifecycleTests.cpp).
        auto processor = synth::AIStateMapper::createModule(typeName);
        auto* mb = dynamic_cast<ModuleBase*>(processor.get());
        if (mb == nullptr)
            continue; // A graph-IO node (e.g. the raw MIDI input processor), not a module card.

        std::vector<bool> voiceModes = {false};
        if (hasPolyParameter(*mb))
            voiceModes.push_back(true);

        AudioEngine engine;
        GraphEditor editor(engine);

        std::vector<juce::String> choiceModes = {{}};
        if (const auto mode = kModeChoices.find(typeName); mode != kModeChoices.end())
            choiceModes.push_back(mode->second.second);

        for (const auto& choiceMode : choiceModes)
            for (const bool poly : voiceModes) {
                SCOPED_TRACE((typeName + (poly ? " (poly)" : " (mono)") + choiceMode).toStdString());
                setPolyIfPresent(*mb, poly);
                if (choiceMode.isNotEmpty()) {
                    setChoiceByName(*mb, kModeChoices.at(typeName).first, choiceMode);
                    // The Custom mode's Morph Z knob shows only with the map's 3D switch on.
                    if (auto* depth = dynamic_cast<juce::AudioParameterBool*>(findParameterByID(mb, "morph3d")))
                        *depth = true;
                    // Morph 4, 5 and 6 likewise need their own switch.
                    for (const auto* id : {"morph4d", "morph5d", "morph6d"})
                        if (auto* direction = dynamic_cast<juce::AudioParameterBool*>(findParameterByID(mb, id)))
                            *direction = true;
                }

                ModuleComponent card(processor.get(), juce::AudioProcessorGraph::NodeID(1), editor);
                // A cable dragged over the folded More row unfolds it, so a knob in there is reachable.
                if (auto* body = card.getCardBody(); body != nullptr && body->hasMoreRow())
                    body->setMoreUnfolded(true);

                // (a) every declared target must resolve to a bound, visible knob -- except the
                // documented no-generic-knob-by-design exceptions above.
                for (const auto& target : mb->getModulationTargets()) {
                    if (targetHasNoGenericKnobByDesign(*mb, target))
                        continue;
                    if ((choiceMode.isEmpty() || kModesHideKnobs.count(typeName) > 0) &&
                        kModeChoices.count(typeName) > 0 && knobHiddenInThisMode(*mb, card, target))
                        continue;
                    SCOPED_TRACE(target.name.toStdString());
                    EXPECT_TRUE(landsOnAKnob(card, target))
                        << "jack \"" << target.name << "\" (channel " << target.channelIndex
                        << ") has no bound knob -- a dropped cable would find nothing to ring";
                }

                // (b) every continuous-parameter knob must be reachable from SOME target.
                std::set<juce::String> targetedParamNames;
                for (const auto& target : mb->getModulationTargets())
                    if (const auto* param = mb->parameterForModTarget(target))
                        targetedParamNames.insert(param->getName(100));

                for (const auto& knobParamName : continuousKnobParamNames(*mb, card)) {
                    if (typeName == "Oscillator" && kOscillatorKnobsWithoutJack.count(knobParamName) > 0)
                        continue;
                    if (typeName == "Wavetable" && knobParamName == "FM Ratio")
                        continue; // a whole multiple that picks the modulator; the FM knob takes the cable
                    EXPECT_TRUE(targetedParamNames.count(knobParamName) > 0)
                        << "knob \"" << knobParamName << "\" has a continuous parameter but no CV jack "
                        << "targets it -- it refuses a dropped modulation cable";
                }
            }
    }
}

// ---- Every press-dragged control shows the value it sets (bug kind: a readout a sibling lacks) ----

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

class DragReadoutGuard : public NeedsDisplayTest {};

// Module types with no card to press (graph plumbing).
const std::set<juce::String> kNoCard = {"Macros",         "Macro In",    "Macro Out",     "Macro Midi In",
                                        "Macro Midi Out", "Audio Input", "Audio Output",  "Midi Input",
                                        "MIDI Keyboard",  "Poly MIDI",   "External MIDI", "Track In",
                                        "Track Audio",    "Rec Tap",     "Hosted Plugin", "Macro Snapshots"};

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
