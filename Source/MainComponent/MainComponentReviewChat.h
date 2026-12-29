#pragma once

#include <juce_core/juce_core.h>

class MainComponent;

/**
 * The chat a project bundle can carry for a reviewer (docs/ai/history.md#a-chat-inside-a-project): shown when the
 * bundle opens, saved by test mode's `saveProject {chat: true}`. A friend of MainComponent; message thread only.
 */
struct MainComponentReviewChat {
    /** Call last in a bundle load. With a chat in `bundleDir` (and a build that reads one, reviewchat::isAllowed())
     *  the AI panel is open at once, without its slide, on that conversation with the keys in the message field.
     *  Otherwise nothing changes. The saved "AI panel open" preference is never touched. */
    static void showFrom(MainComponent& mc, const juce::File& bundleDir);

    /** Saves the project to `bundleDir` and the open chat into it. Returns an empty string, or why it failed; an
     *  empty chat fails before anything is written. `messages` gets the number of messages saved. */
    static juce::String save(MainComponent& mc, const juce::File& bundleDir, int& messages);
};
