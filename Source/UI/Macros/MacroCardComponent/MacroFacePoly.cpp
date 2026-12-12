// MacroFacePoly.cpp -- the face's Poly switch: its state from the members, and its look.
#include "MacroFacePoly.h"

#include "AudioEngine/AudioEngine.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/ChannelFlows/PolyVoiceGraph.h"
#include "Modules/MacroInletModule.h"
#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/ButtonStateEase.h"
#include <algorithm>

namespace synth {

MacroPolyState macroPolyState(const MacroSet& macros, const juce::String& macroId,
                              const macro_face::MemberLookup& lookup) {
    MacroPolyState state;
    for (const auto& uuid : macros.descendantMembers(macroId)) {
        auto* node = lookup(uuid);
        if (node == nullptr || !hasPolyParameter(node->getProcessor()))
            continue;
        state.nodes.push_back(node->nodeID);
        state.poly += isProcessorPoly(node->getProcessor()) ? 1 : 0;
    }
    std::sort(state.nodes.begin(), state.nodes.end(), [](auto a, auto b) { return a.uid < b.uid; });
    return state;
}

MacroPolyState macroPolyState(GraphEditor& editor, const juce::String& macroId) {
    return macroPolyState(editor.getMacros(), macroId,
                          [&editor](const juce::String& uuid) -> juce::AudioProcessorGraph::Node* {
                              return editor.getAudioEngine().getGraph().getNodeForId(
                                  editor.getMacroController().resolveMemberNodeId(uuid));
                          });
}

MacroFacePolyPill::MacroFacePolyPill() {
    setButtonText("Poly");
    setComponentID("Poly");
    setClickingTogglesState(false);
    ui::setTogglePillStyle(*this, true);
}

void MacroFacePolyPill::show(const MacroPolyState& state) {
    const bool on = state.total() > 0 && state.poly == state.total();
    const juce::String word = on ? "on" : state.isMixed() ? "mixed" : "off";
    const auto name = "Poly, " + word + ", " + juce::String(state.poly) + " of " + juce::String(state.total()) +
                      (state.total() == 1 ? " module" : " modules");
    const bool mixedChanged = (bool)getProperties()[ui::ButtonStateEase::kMixedProperty] != state.isMixed();
    if (name != getTitle()) {
        setTitle(name);
        setTooltip(state.isMixed() ? "Some modules inside play several notes at once. Click to switch them all on."
                                   : "Play several notes at once. Switches every module inside.");
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    }
    getProperties().set(ui::ButtonStateEase::kMixedProperty, state.isMixed());
    setToggleState(on, juce::dontSendNotification);
    if (mixedChanged)
        repaint();
}

} // namespace synth
