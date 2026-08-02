#pragma once

#include "AIProvider.h"
#include "AIStateMapper.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <memory>
#include <vector>

class AppUndoManager; // Forward declaration — the service only holds a non-owning pointer.

namespace synth {

/**
 * @class AIIntegrationService
 * @brief Orchestrates AI interactions and bridges them with the synth engine.
 */
class AIIntegrationService {
public:
    /**
     * @param graph The graph AI patches are applied to.
     * @param undoManager Optional — when supplied, applyPatch() becomes undoable. Defaults to null so
     *                    callers that don't own an undo manager (e.g. tests) keep working unchanged.
     */
    AIIntegrationService(juce::AudioProcessorGraph& graph, AppUndoManager* undoManager = nullptr);
    ~AIIntegrationService();

    /**
     * @brief Installs (or clears) the undo manager used to make applyPatch() undoable.
     */
    void setUndoManager(AppUndoManager* um) { undoManager = um; }

    /**
     * @class Listener
     * @brief Interface for observing AI-driven changes to the synthesizer state.
     */
    class Listener {
    public:
        virtual ~Listener() = default;
        // Called BEFORE the patch is applied to the graph — listeners must tear down any UI that holds
        // references into the graph's processors (e.g. detach module components so ScopeComponent timers
        // stop) before the old processors/VisualBuffers are freed. Default no-op for listeners that don't.
        virtual void aiPatchAboutToApply() {}
        virtual void aiPatchApplied() = 0;
    };

    void addListener(Listener* l) { listeners.add(l); }
    void removeListener(Listener* l) { listeners.remove(l); }

    void setProvider(std::unique_ptr<AIProvider> newProvider);

    /**
     * @brief Maximum number of retained user/assistant turn pairs, beyond the system prompt.
     *        Oldest pairs are trimmed first once this cap is exceeded.
     */
    static constexpr int kMaxHistoryTurns = 8;

    /**
     * @brief Sends a user message and gets a response.
     * @return A handle for cancelRequest(), or AIProvider::kInvalidRequestId if no provider is
     *         installed or the provider rejected the request (the callback has already fired).
     */
    AIProvider::RequestId sendMessage(const juce::String& text, AIProvider::CompletionCallback callback,
                                      bool useStructuredOutput = false);

    /**
     * @brief Abandons an in-flight request obtained from sendMessage().
     *
     * The caller's callback still fires exactly once, with AIErrorKind::Cancelled, and no
     * assistant turn is added to the history. A stale or unknown handle is a safe no-op.
     */
    void cancelRequest(AIProvider::RequestId requestId);

    /**
     * @brief Applies a JSON patch to the graph.
     */
    bool applyPatch(const juce::String& jsonString, bool mergeMode = false);

    /**
     * @brief Why the most recent applyPatch() returned false, in human-readable form.
     *
     * Empty when the last apply succeeded. Callers MUST surface this — a rejected patch that is
     * swallowed silently looks to the user like a dead Apply/Merge button.
     */
    const juce::String& getLastPatchError() const { return lastPatchError; }

    /**
     * @brief Returns the current graph state as a JSON string for context.
     */
    juce::String getPatchContext();

    /**
     * @brief Returns the chat history.
     */
    const std::vector<AIProvider::Message>& getHistory() const { return chatHistory; }

    /**
     * @brief Clears the chat history (except system prompt).
     */
    void clearHistory();

    /**
     * @brief Model management methods.
     */
    void setModel(const juce::String& name);
    juce::String getCurrentModel() const;
    void fetchAvailableModels(std::function<void(const juce::StringArray& models, bool success)> callback);

private:
    std::unique_ptr<AIProvider> provider;
    std::vector<AIProvider::Message> chatHistory;
    juce::AudioProcessorGraph& audioGraph;
    AppUndoManager* undoManager = nullptr;
    juce::String lastPatchError;
    juce::ListenerList<Listener> listeners;

    void initSystemPrompt();

    /**
     * @brief Helper to extract JSON from a response that might contain conversational text.
     */
    juce::String extractJsonFromResponse(const juce::String& response);

    /**
     * @brief Builds the patch-augmented request content for a user message, without mutating chatHistory.
     */
    juce::String buildPatchAugmentedContent(const juce::String& text);

    /**
     * @brief Trims chatHistory to the system prompt plus the most recent kMaxHistoryTurns pairs,
     *        removing oldest whole user+assistant pairs so history never starts on an assistant turn.
     */
    void trimHistory();

    JUCE_DECLARE_WEAK_REFERENCEABLE(AIIntegrationService)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AIIntegrationService)
};

} // namespace synth
