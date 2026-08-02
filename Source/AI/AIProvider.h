#pragma once

#include <cstddef>
#include <functional>
#include <juce_core/juce_core.h>
#include <type_traits>
#include <utility>
#include <vector>

namespace synth {

/**
 * @brief Why a request ended.
 *
 * `success == true` always means `None`. The distinction that matters to callers is
 * Cancelled vs Failed: a cancelled request produced no assistant turn and must not be
 * shown or stored as one, whereas a failure is worth surfacing to the user.
 */
enum class AIErrorKind {
    None,      // Completed normally.
    Cancelled, // cancel() was called for this request; whatever the model had produced is discarded.
    Failed     // Anything else: no model selected, connection refused, HTTP error, shutdown.
};

/**
 * @class AIProvider
 * @brief Abstract interface for AI backends (Ollama, OpenAI, etc.)
 */
class AIProvider {
public:
    virtual ~AIProvider() = default;

    /**
     * @brief Structure representing a message in a conversation
     */
    struct Message {
        juce::String role; // "system", "user", or "assistant"
        juce::String content;
    };

    /**
     * @brief Callback invoked exactly once per accepted request.
     *
     * Constructible from either `(response, success)` or `(response, success, AIErrorKind)`.
     * The two-argument form predates cancellation support and is still the right choice for
     * the many call sites that treat every non-success identically; the three-argument form
     * is for callers that must tell a user cancellation apart from a real failure. Keeping
     * both means adding AIErrorKind did not have to churn (or risk silently changing) two
     * dozen existing callbacks.
     */
    class CompletionCallback {
    public:
        CompletionCallback() = default;
        CompletionCallback(std::nullptr_t) {}

        template <typename F, typename D = std::decay_t<F>,
                  std::enable_if_t<!std::is_same_v<D, CompletionCallback> &&
                                       std::is_invocable_v<D&, const juce::String&, bool, AIErrorKind>,
                                   int> = 0>
        CompletionCallback(F&& f)
            : fn(std::forward<F>(f)) {}

        template <typename F, typename D = std::decay_t<F>,
                  std::enable_if_t<!std::is_same_v<D, CompletionCallback> &&
                                       std::is_invocable_v<D&, const juce::String&, bool> &&
                                       !std::is_invocable_v<D&, const juce::String&, bool, AIErrorKind>,
                                   int> = 0>
        CompletionCallback(F&& f)
            : fn([inner = std::forward<F>(f)](const juce::String& text, bool success, AIErrorKind) mutable {
                inner(text, success);
            }) {}

        void operator()(const juce::String& response, bool success, AIErrorKind error = AIErrorKind::None) const {
            if (fn)
                fn(response, success, error);
        }

        explicit operator bool() const noexcept { return static_cast<bool>(fn); }

    private:
        std::function<void(const juce::String&, bool, AIErrorKind)> fn;
    };

    /**
     * @brief Handle identifying one in-flight request, for cancel().
     *
     * kInvalidRequestId is never handed out, so a default-constructed handle is always
     * safe to pass to cancel().
     */
    using RequestId = juce::uint64;
    static constexpr RequestId kInvalidRequestId = 0;

    /**
     * @brief Sends a prompt to the AI and calls the callback when the response is ready.
     * @param conversation The chat history
     * @param callback Callback for result
     * @param responseSchema Optional JSON schema for structured output
     * @return A handle for cancel(). kInvalidRequestId if the request was rejected outright
     *         (the callback has already fired in that case).
     */
    virtual RequestId sendPrompt(const std::vector<Message>& conversation, CompletionCallback callback,
                                 const juce::var& responseSchema = juce::var()) = 0;

    /**
     * @brief Abandons a queued or in-flight request.
     *
     * Contract:
     *  - The request's callback still fires exactly once, with AIErrorKind::Cancelled.
     *    A cancelled caller is never left hanging.
     *  - The request must not go on blocking requests queued behind it.
     *  - An unknown, already-completed or already-cancelled id is a safe no-op.
     *
     * Default implementation does nothing, for providers that complete synchronously.
     */
    virtual void cancel(RequestId requestId) { juce::ignoreUnused(requestId); }

    /**
     * @brief Returns the name of the provider.
     */
    virtual juce::String getProviderName() const = 0;

    /**
     * @brief Sets the model to use for completion.
     */
    virtual void setModel(const juce::String& name) = 0;

    /**
     * @brief Returns the current model name.
     */
    virtual juce::String getCurrentModel() const = 0;

    /**
     * @brief Fetches all available models from the provider.
     */
    virtual void fetchAvailableModels(std::function<void(const juce::StringArray& models, bool success)> callback) = 0;
};

} // namespace synth
