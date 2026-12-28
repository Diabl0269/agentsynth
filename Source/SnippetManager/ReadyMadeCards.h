#pragma once

#include "SnippetManager.h"

namespace synth {

/** The custom-module cards that ship inside the app (assets/ready-made-cards/, embedded as binary data). Read only:
 *  nothing here writes, renames or deletes, and the user's snippets folder is never involved. A card is listed, dragged
 *  and inserted as a saved custom module is, through the same untrusted snippet insert. */
class ReadyMadeCards {
public:
    /** Every bundled card, by name. */
    static juce::Array<SnippetInfo> list();

    /** The name a drag payload and the snippet provider know a bundled card by. It holds a "/", which no file name
     *  can, so a user's snippet of the same name is never this card and this card is never the user's file. */
    static juce::String keyForName(const juce::String& name) { return juce::String(kKeyPrefix) + name; }
    static bool isKey(const juce::String& key) { return key.startsWith(kKeyPrefix); }

    /** What a library key stands for: the bundled card for one of keyForName(), otherwise the user's snippet of that
     *  name in `userDir`. A void var when there is none. */
    static juce::var load(const juce::File& userDir, const juce::String& key);

private:
    static constexpr const char* kKeyPrefix = "ready-made/";
};

} // namespace synth
