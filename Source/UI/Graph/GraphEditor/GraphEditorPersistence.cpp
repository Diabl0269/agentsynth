// GraphEditorPersistence.cpp
//
// Patch save/load/new-patch. GraphEditor is declared in GraphEditor.h;
// sibling GraphEditor*.cpp files in this directory hold the rest of the class.

#include "AudioEngine/AudioEngine.h"
#include "GraphEditor.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "PresetManager.h"
#include "Project/SafeFileWrite.h"
#include "ProjectBundle.h"
#include "SnippetManager.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"

// patchDocument holds the top-level JSON keys this build doesn't understand (e.g. a future
// "timeline"), stashed on load and re-merged on save so re-saving with an older build never destroys
// a newer build's data. It is per-loaded-file (newPatch() clears it) and only the user preset
// save/load path (savePreset/loadPreset) touches it -- undo/redo, snippets and AI apply must not.
bool GraphEditor::savePreset(juce::File file) {
    auto json = synth::AIStateMapper::graphToJSON(audioEngine.getGraph());
    // Re-merge whatever unknown top-level keys were stashed on the last load (e.g. a future
    // build's "timeline") — graphToJSON only knows about the keys this build understands.
    json = patchDocument.toVar(json);
    return synth::writeTextSafely(file, juce::JSON::toString(json));
}

// Loads a factory preset by index. Detaches existing module components (stopping their scope timers)
// BEFORE the graph is cleared, so no ScopeComponent reads a freed VisualBuffer. Returns true if loaded.
bool GraphEditor::loadFactoryPreset(int index) {
    // Tear down existing module components (which stops their ScopeComponent timers) BEFORE
    // PresetManager clears the graph and frees the old VisualBuffers — otherwise a scope timer can
    // fire and read a freed buffer (use-after-free). Mirrors the safe order used by the test harness.
    cardKeyboard_->getAllEqs().close(); // another project
    detachAllModuleComponents();
    bool loaded = synth::PresetManager::loadPreset(index, audioEngine.getGraph());
    updateComponents();
    return loaded;
}

// Clears the canvas to the empty state (New Patch). Detaches module components (stopping scope timers)
// BEFORE clearing the graph — same safe ordering as loadFactoryPreset. The clear is recorded as an
// undoable structural change when undoManager is present; MainComponent::newPatch() then drops that
// history, so Cmd+Z after File > New does nothing.
void GraphEditor::newPatch() {
    auto& graph = audioEngine.getGraph();

    auto doClear = [this, &graph] {
        // Detach BEFORE clearing — same ordering as loadFactoryPreset — so no ScopeComponent
        // timer fires against a freed VisualBuffer after graph.clear().
        cardKeyboard_->getAllEqs().close(); // another project
        detachAllModuleComponents();
        graph.clear();
        // A fresh patch has no file behind it — preserved keys are per-loaded-file and must
        // never be resurrected into it.
        patchDocument.clear();
        macros.clear();

        // Seed a fresh Audio Output immediately, in the same undo step as the clear, so
        // the first channel's Master splice (synth::spliceMasterNode) has something to target
        // right away — otherwise a bare Track Audio in a brand-new project is silently unheard
        // until the user manually adds an Audio Output.
        if (auto processor = synth::AIStateMapper::createModule("Audio Output")) {
            if (auto node = graph.addNode(std::move(processor))) {
                synth::AIStateMapper::ensureNodeUuid(node.get());
                node->properties.set("x", synth::LayoutUtil::kArrangeOriginX);
                node->properties.set("y", synth::LayoutUtil::kArrangeOriginY);
            }
        }

        updateComponents(); // reconciles the view around the fresh Audio Output
    };

    if (undoManager) {
        undoManager->recordStructuralChange(graph, doClear);
    } else {
        doClear();
    }
    repaint();
}

juce::String GraphEditor::loadPreset(juce::File file, bool append) {
    auto json = juce::JSON::parse(file);
    if (!json.isObject())
        return "Could not parse preset file.";
    auto& graph = audioEngine.getGraph();

    if (append) {
        // "Add on top": the loaded patch is a self-contained sub-graph, so drop it through the
        // same machinery a pasted group uses. prepareForInsert renumbers its node ids to a free
        // base, so it COEXISTS with - and never matches-and-overwrites - the current patch; its Audio
        // Output is deduped onto the graph's existing one (see applyJSONToGraph); and it is a
        // trusted user file, so it is inserted on the trusted path, which carries the patch's "state"
        // (a loaded Sampler, a Wavetable table) the untrusted validator a dropped snippet runs would
        // refuse. The whole thing is one undo batch, and the freshly added modules are left selected so
        // the user can nudge the dropped group right away; the view is then fit to show the result.
        std::vector<juce::AudioProcessorGraph::NodeID> added;
        std::vector<synth::Macro> addedMacros;
        auto doInsert = [this, &graph, &json, &added, &addedMacros] {
            detachAllModuleComponents(); // stops scope timers before the graph is mutated
            added = synth::SnippetManager::insertSnippet(json, graph, juce::Point<int>(),
                                                         /*includeExtraState=*/true, &addedMacros,
                                                         /*trustedPayload=*/true);
            audioEngine.updateModuleNames(); // same as the replace path below: "Diva 2" right away
            for (auto& macro : addedMacros)
                macros.add(macro);
            updateComponents(); // reconcile the view, prune stale macros against surviving nodes
        };
        if (undoManager)
            undoManager->recordGraphAndMacroChange(graph, macros, doInsert);
        else
            doInsert();

        if (added.empty())
            return "Could not apply preset to graph.";
        // Leave the imported modules selected and bring the (kept-coordinates) group on-screen.
        applySelectionChange(added);
        fitViewToModules();
        repaint();
        return {};
    }

    // REPLACE: rebuild the graph from scratch. Preserving each node's saved uid (the
    // applyJSONToGraph trusted path) keeps ids stable across an undo/redo, and wrapping the whole
    // rebuild in an undo batch is what makes the load reversible at all: an unwrapped clear+rebuild
    // left the history unaware of the swap, so a following redo had nothing to restore.
    bool ok = false;
    auto doReplace = [this, &graph, &json, &ok] {
        cardKeyboard_->getAllEqs().close(); // another project
        detachAllModuleComponents();        // stops scope timers before the graph is cleared
        ok = synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/true);
        if (ok) {
            patchDocument.loadFromVar(json);                     // preserve per-file unknown keys (a trusted load)
            synth::ProjectBundle::moveOntoCanvas(graph, macros); // an old patch's card left of the wall
        }
        audioEngine.updateModuleNames(); // a loaded second Diva reads "Diva 2" right away, not on the next edit
        updateComponents();              // reconcile the view to whatever state the graph is in
    };
    if (undoManager)
        undoManager->recordGraphAndMacroChange(graph, macros, doReplace);
    else
        doReplace();
    fitViewToModules();
    repaint();
    return ok ? juce::String() : juce::String("Could not apply preset to graph.");
}
