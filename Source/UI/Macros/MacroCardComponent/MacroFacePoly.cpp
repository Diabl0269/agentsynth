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
                              const macro_face::MemberLookup& lookup, const PolyNameLookup& nameOf) {
    struct Member {
        juce::AudioProcessorGraph::NodeID node;
        juce::String name;
        bool poly;
    };
    std::vector<Member> members;
    for (const auto& uuid : macros.descendantMembers(macroId)) {
        auto* node = lookup(uuid);
        if (node == nullptr || !hasPolyParameter(node->getProcessor()))
            continue;
        auto& processor = *node->getProcessor();
        members.push_back({node->nodeID, nameOf ? nameOf(node->nodeID, processor) : processor.getName(),
                           isProcessorPoly(&processor)});
    }
    std::sort(members.begin(), members.end(), [](const auto& a, const auto& b) { return a.node.uid < b.node.uid; });
    MacroPolyState state;
    for (const auto& m : members) {
        state.nodes.push_back(m.node);
        state.names.push_back(m.name);
        state.isPoly.push_back(m.poly);
        state.poly += m.poly ? 1 : 0;
    }
    return state;
}

MacroPolyState macroPolyState(GraphEditor& editor, const juce::String& macroId) {
    return macroPolyState(
        editor.getMacros(), macroId,
        [&editor](const juce::String& uuid) -> juce::AudioProcessorGraph::Node* {
            return editor.getAudioEngine().getGraph().getNodeForId(
                editor.getMacroController().resolveMemberNodeId(uuid));
        },
        [&editor](juce::AudioProcessorGraph::NodeID id, juce::AudioProcessor& processor) {
            return editor.getModuleTitle(id, &processor);
        });
}

namespace {

constexpr int kTooltipCap = 90;   // the longest hover tip any card keeps (ThemeSweepTooltips)
constexpr int kTitleNamesCap = 3; // more modules than this and the screen-reader name keeps to the count

juce::String namesWithState(const MacroPolyState& state, int shown) {
    juce::StringArray parts;
    for (int i = 0; i < shown; ++i)
        parts.add(state.names[(size_t)i] + (state.isPoly[(size_t)i] ? " on" : " off"));
    auto text = parts.joinIntoString(", ");
    if (shown < state.total())
        text << " and " << (state.total() - shown) << " more";
    return text;
}

juce::String clickWords(const MacroPolyState& state) {
    const bool toOn = state.poly < state.total();
    const auto which = state.total() == 1 ? "it" : state.total() == 2 ? "both" : "all";
    return juce::String("Click to switch ") + which + (toOn ? " on" : " off");
}

} // namespace

// Names as many modules as fit the cap (at most four, a long list reads as noise), the rest as "and N more".
juce::String macroPolyTooltip(const MacroPolyState& state) {
    if (state.total() == 0)
        return "Play several notes at once";
    const auto tail = ". " + clickWords(state);
    for (int shown = std::min(state.total(), 4); shown >= 1; --shown) {
        const auto text = "Poly: " + namesWithState(state, shown) + tail;
        if (text.length() <= kTooltipCap)
            return text;
    }
    // One name alone is too long: keep the start of it.
    auto first = state.names.front().substring(0, 24) + "..." + (state.isPoly.front() ? " on" : " off");
    return "Poly: " + first + (state.total() > 1 ? " and " + juce::String(state.total() - 1) + " more" : "") + tail;
}

juce::String macroPolyTitle(const MacroPolyState& state) {
    const bool on = state.total() > 0 && state.poly == state.total();
    const juce::String word = on ? "on" : state.isMixed() ? "mixed" : "off";
    auto title = "Poly, " + word + ", " + juce::String(state.poly) + " of " + juce::String(state.total()) +
                 (state.total() == 1 ? " module" : " modules");
    if (state.total() > 0 && state.total() <= kTitleNamesCap)
        title << ": " << namesWithState(state, state.total());
    return title;
}

MacroFacePolyPill::MacroFacePolyPill() {
    setButtonText("Poly");
    setComponentID("Poly");
    setClickingTogglesState(false);
    ui::setTogglePillStyle(*this, true);
}

void MacroFacePolyPill::show(const MacroPolyState& state) {
    const bool on = state.total() > 0 && state.poly == state.total();
    const auto name = macroPolyTitle(state);
    const auto tip = macroPolyTooltip(state);
    const bool mixedChanged = (bool)getProperties()[ui::ButtonStateEase::kMixedProperty] != state.isMixed();
    if (name != getTitle() || tip != getTooltip()) {
        setTitle(name);
        setTooltip(tip);
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    }
    getProperties().set(ui::ButtonStateEase::kMixedProperty, state.isMixed());
    setToggleState(on, juce::dontSendNotification);
    if (mixedChanged)
        repaint();
}

} // namespace synth
