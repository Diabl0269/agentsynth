#include "GraphEditorKeyJacks.h"

#include "AudioEngine/AudioEngine.h"
#include "GraphEditor.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"

namespace synth::ui {

namespace {

ModuleComponent* cardOf(GraphEditor& editor, const juce::AudioProcessor& processor) {
    for (auto* card : editor.getModuleComponents())
        if (card != nullptr && card->getModule() == &processor)
            return card;
    return nullptr;
}

} // namespace

// The engine publishes the plugged keys on the graph's own change message, which comes after the edit; the jacks are
// needed inside it (a card laid out on the old set would drop the new cable as one on a hidden jack), so they are read
// here first. The set a card was laid out for is kept on the card itself; one with none was just built on the current
// set. The walk starts at the graph, never at a card: while a module is being deleted its card still points at the
// freed processor.
void syncKeyJacks(GraphEditor& editor) {
    static const juce::Identifier laidOutKeys("laidOutKeys");
    editor.getAudioEngine().refreshSidechainKeys();
    for (auto* node : editor.getAudioEngine().getGraph().getNodes()) {
        const auto* eq = dynamic_cast<const ParametricEQModule*>(node->getProcessor());
        auto* card = eq != nullptr ? cardOf(editor, *eq) : nullptr;
        if (card == nullptr)
            continue;
        const int shown = (int)eq->getShownKeys();
        const auto before = card->getProperties()[laidOutKeys];
        card->getProperties().set(laidOutKeys, shown);
        if (!before.isVoid() && (int)before != shown)
            card->glidePortLayout();
    }
}

} // namespace synth::ui
