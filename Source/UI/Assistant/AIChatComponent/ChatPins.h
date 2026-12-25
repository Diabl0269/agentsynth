#pragma once

// ChatPins: the things the user added to the chat by name (Ask Synthy about this, the + menu, @ names, drops). A pin
// stays through sends until its x or a new chat (docs/ai/chat-pins.md). Each is kept by a stable id, never
// by its name, so it follows a rename and comes back when a delete is undone.

#include "ChatNameLinks.h"
#include "SelectionContext.h"
#include <functional>
#include <optional>
#include <vector>

namespace synth {

struct ChatPins {
    /** What the app knows about the project; each is empty when nothing is wired (a pin then keeps its own words). */
    struct Hooks {
        /** The pin as the project words it now; none when what it names is deleted. */
        std::function<std::optional<selectionctx::Part>(const selectionctx::Part&)> resolve;
        /** The pin for a card, track or clip the + menu or an @ name picked. */
        std::function<std::optional<selectionctx::Part>(namelinks::PartKind, std::int64_t id)> forLink;
        /** Lights (or unlights) what the pin names, while the pointer or the keys are on its chip. */
        std::function<void(const selectionctx::Part&, bool on)> light;
        /** Shows the user a short notice. */
        std::function<void(const juce::String&)> notify;
    };
    Hooks hooks;

    /** The most things pinned at once. */
    static constexpr int kMax = 8;

    enum class Added { yes, no, full };
    /** Pins `part`: `no` when it is deleted, unnamed or already held, `full` when the cap is reached. A held pin whose
     *  target is deleted gives up its place first, the oldest one. */
    Added add(const selectionctx::Part& part);
    bool has(const juce::String& key) const;
    void remove(const juce::String& key);
    void clear() { held_.clear(); }
    /** The pins that still name something, worded as of now, in the order added. A deleted thing's pin stays held. */
    std::vector<selectionctx::Part> current();
    /** What a message was sent with, as the project words each thing now; the ones deleted since are left out. */
    selectionctx::Snapshot asOfNow(const selectionctx::Snapshot& sent) const;

private:
    std::optional<selectionctx::Part> resolved(const selectionctx::Part& part) const;
    std::vector<selectionctx::Part> held_;
};

/** The live selection without the things in `excluded` (by selectionctx::keyOf): a part naming several keeps the rest.
 */
std::vector<selectionctx::Part> withoutKeys(const selectionctx::Snapshot& live, const juce::StringArray& excluded);

} // namespace synth
