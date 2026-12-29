#include "GraphEditorCableDropMenu.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "GraphEditor.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/PortPanel/PortConnector.h"
#include "UI/Graph/ProjectLoad/LoadRevealAnimator.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include <algorithm>

namespace synth::ui {

namespace {

constexpr size_t kMaxCableDropRows = 6;

using Rows = std::vector<CableDropRow>;

bool hasRole(const CableDropSource& source, PortRole role) {
    return std::find(source.roles.begin(), source.roles.end(), role) != source.roles.end();
}

// Destinations for a cable leaving an audio output, by what usually follows that module.
Rows audioDestinations(const juce::String& from) {
    if (from == "Filter")
        return {{"VCA", "Audio"}, {"Distortion", "Audio"}, {"Delay", "Audio"}, {"Reverb", "Audio"}};
    if (from == "VCA")
        return {
            {"Delay", "Audio"}, {"Reverb", "Audio"}, {"Chorus", "Audio"}, {"Distortion", "Audio"}, {"Filter", "Audio"}};
    if (from == "Delay" || from == "Reverb" || from == "Chorus" || from == "Distortion" || from == "Phaser" ||
        from == "Flanger" || from == "Compressor")
        return {{"Reverb", "Audio"},
                {"Delay", "Audio"},
                {"Parametric EQ", "Audio"},
                {"Compressor", "Audio"},
                {"VCA", "Audio"}};
    return {{"Filter", "Audio"}, {"VCA", "Audio"}, {"Distortion", "Audio"}, {"Delay", "Audio"}, {"Reverb", "Audio"}};
}

Rows modulationDestinations(const juce::String& from) {
    if (from == "ADSR")
        return {{"VCA", "CV"}, {"Filter", "Cutoff"}, {"Oscillator", "Level"}, {"Filter", "Resonance"}};
    return {
        {"Filter", "Cutoff"}, {"VCA", "CV"}, {"Oscillator", "Fine"}, {"Oscillator", "Pulse Width"}, {"Delay", "Time"}};
}

Rows destinationsFor(const CableDropSource& source) {
    if (source.isMidi)
        return {{"Poly MIDI", "MIDI"},
                {"Oscillator", "MIDI"},
                {"ADSR", "MIDI"},
                {"Sampler", "MIDI"},
                {"Wavetable", "MIDI"}};
    Rows rows;
    if (hasRole(source, PortRole::Pitch))
        rows = {{"Oscillator", "Pitch"}, {"Wavetable", "Pitch"}};
    if (hasRole(source, PortRole::Gate)) {
        rows.push_back({"ADSR", "Gate"});
        rows.push_back({"Sample & Hold", "Trigger"});
    }
    if (hasRole(source, PortRole::Pitch))
        rows.push_back({"Sample & Hold", "Signal"});
    else if (hasRole(source, PortRole::Gate))
        rows.push_back({"VCA", "CV"});
    if (!rows.empty())
        return rows;
    return hasRole(source, PortRole::ModCV) ? modulationDestinations(source.moduleType)
                                            : audioDestinations(source.moduleType);
}

// Sources for a cable dragged out of an input.
Rows sourcesFor(const CableDropSource& source) {
    if (source.isMidi)
        return {{"MIDI Keyboard", "MIDI"},
                {"Sequencer", "MIDI"},
                {"Poly Sequencer", "MIDI"},
                {"Drum Sequencer", "MIDI"},
                {"External MIDI", "MIDI"}};
    if (hasRole(source, PortRole::Pitch))
        return {{"Poly MIDI", "Poly Out"}, {"LFO", "CV"}, {"Sample & Hold", "CV"}};
    if (hasRole(source, PortRole::Gate))
        return {{"Poly MIDI", "Poly Out"}, {"LFO", "CV"}, {"Comparator", "Gate"}};
    if (hasRole(source, PortRole::ModCV)) {
        if (source.moduleType == "VCA")
            return {{"ADSR", "Env"}, {"LFO", "CV"}, {"Envelope Follower", "Env"}};
        return {{"LFO", "CV"}, {"ADSR", "Env"}, {"Envelope Follower", "Env"}, {"Sample & Hold", "CV"}};
    }
    return {{"Oscillator", "Audio"}, {"Wavetable", "Audio"}, {"Noise", "Audio"}, {"Sampler", "Audio"}};
}

// The factory name the tables use; the three envelope keys are one module.
juce::String cableDropTypeName(juce::AudioProcessor* processor) {
    auto* module = dynamic_cast<ModuleBase*>(processor);
    if (module == nullptr)
        return {};
    if (module->getModuleType() == ModuleType::ADSR)
        return "ADSR";
    return synth::AIStateMapper::getFactoryTypeName(processor);
}

// The source facts of `jack`; an empty role list when the node is gone.
CableDropSource describeCableSource(GraphEditor& editor, const PortRef& jack) {
    CableDropSource source;
    source.isInput = jack.isInput;
    source.isMidi = jack.isMidi;
    auto* node = editor.getAudioEngine().getGraph().getNodeForId(jack.node);
    if (node == nullptr)
        return source;
    auto* module = dynamic_cast<ModuleBase*>(node->getProcessor());
    source.moduleType = cableDropTypeName(node->getProcessor());
    if (jack.isMidi)
        source.roles = {PortRole::Midi};
    else if (module == nullptr)
        source.roles = {PortRole::Audio};
    else
        for (const auto& t : module->getJackTargets(jack.jack, jack.isInput))
            source.roles.push_back(t.role);
    return source;
}

template <class Component>
bool isOver(Component& component, juce::Point<int> screenPos) {
    return component.isVisible() && component.getLocalBounds().contains(component.getLocalPoint(nullptr, screenPos));
}

// A release is on empty canvas when nothing of the canvas is under it: no card, folded macro card or overlay control.
bool releasedOnEmptyCanvas(GraphEditor& editor, juce::Component& canvas,
                           const juce::OwnedArray<MacroCardComponent>& macroCards, ModuleComponent& card,
                           juce::Point<int> screenPos) {
    if (!editor.getLocalBounds().contains(editor.getLocalPoint(nullptr, screenPos)))
        return false;
    // A jack's hit area reaches past its card's edge: a plain click there is not a drop.
    if (card.getPortForPoint(card.getLocalPoint(nullptr, screenPos)).has_value())
        return false;
    for (auto* other : editor.getModuleComponents())
        if (other != nullptr && isOver(*other, screenPos))
            return false;
    for (auto* macro : macroCards)
        if (macro != nullptr && isOver(*macro, screenPos))
            return false;
    for (auto* child : editor.getChildren())
        if (child != &canvas && child->isVisible() && child->getComponentAt(child->getLocalPoint(nullptr, screenPos)))
            return false;
    return true;
}

} // namespace

std::vector<CableDropRow> cableDropSuggestions(const CableDropSource& source) {
    Rows rows = source.isInput ? sourcesFor(source) : destinationsFor(source);
    rows.erase(std::remove_if(rows.begin(), rows.end(),
                              [&](const CableDropRow& row) { return row.moduleType == source.moduleType; }),
               rows.end());
    if (rows.size() > kMaxCableDropRows)
        rows.resize(kMaxCableDropRows);
    return rows;
}

std::optional<CableDropRequest> cableDropOnEmptyCanvas(GraphEditor& editor, juce::Component& canvas,
                                                       const juce::OwnedArray<MacroCardComponent>& macroCards,
                                                       ModuleComponent& card, int jack, bool isInput, bool isMidi,
                                                       juce::Point<int> screenPos) {
    if (editor.getLoadReveal().isBlockingEdits() || !releasedOnEmptyCanvas(editor, canvas, macroCards, card, screenPos))
        return std::nullopt;
    const PortRef from{card.getNodeId(), isMidi ? juce::AudioProcessorGraph::midiChannelIndex : jack, isInput, isMidi};
    // Dragging out of an input that already has a cable is picking that cable up, not starting a new one.
    if (isInput && !listPortConnections(editor, from).empty())
        return std::nullopt;
    auto choices = cableDropSuggestions(describeCableSource(editor, from));
    if (choices.empty())
        return std::nullopt;
    return CableDropRequest{from, screenPos, canvas.getLocalPoint(nullptr, screenPos), std::move(choices)};
}

void showCableDropMenu(GraphEditor& editor, const CableDropRequest& request,
                       const std::function<void(juce::PopupMenu&)>& hook) {
    const juce::Component::SafePointer<GraphEditor> safe(&editor);
    juce::PopupMenu menu;
    menu.addSectionHeader(request.from.isInput ? "Add a source" : "Add and connect");
    for (const auto& row : request.choices)
        menu.addItem(row.label(), [safe, row, from = request.from, at = request.canvasPos] {
            if (safe != nullptr && !safe->getLoadReveal().refuseEdit())
                PortConnector::addModuleAndConnect(*safe, from, row.moduleType,
                                                   PortConnector::DropTarget{at, row.port});
        });
    if (hook)
        hook(menu);
    else if (editor.isShowing())
        menu.showMenuAsync(contextMenuOptionsAtPoint(request.screenPos));
}

} // namespace synth::ui
