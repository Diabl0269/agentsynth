#pragma once

#include <juce_core/juce_core.h>
#include <optional>

namespace synth::cardreply {

/** What a reply carries about the card it builds on: the card's title, one line of what it holds, and whether that line
 *  lists changes ("That card changed: ...") or describes a song ("That card is: ..."). */
struct Quote {
    juce::String title;
    juce::String detail;
    bool song = false;
    juce::StringArray tracks;   // the tracks that card's plan built or edited, by name
    juce::StringArray sections; // a song plan's sections ("Drop, 32 bars, Am"), set only when a question needs them
    /** `change` builds on the card; `question` asks about it; `waiting` is a song plan not built yet that the user
     * asked something beside, without replying on its card (a reopened chat then shows no quote for it). */
    enum class Use { change, question, waiting } use = Use::change;
};

/** The title with newlines and the closing bracket made safe for the one-line header of the block. */
inline juce::String cleanTitle(const juce::String& title) {
    return title.replace("\r", " ").replace("\n", " ").replace("]", ")").trim();
}

/** The text that goes to the model: a fixed context block, then `userText`. A quote with no detail leaves the detail
 *  line out (what a saved chat keeps). */
inline juce::String build(const Quote& quote, const juce::String& userText) {
    const bool waiting = quote.use == Quote::Use::waiting;
    juce::String block;
    block << (waiting ? "[Song plan waiting to be built: " : "[Reply to earlier card: ") << cleanTitle(quote.title)
          << "]\n";
    const auto detail = quote.detail.replace("\r", " ").replace("\n", " ").trim();
    if (detail.isNotEmpty())
        block << (quote.song ? "That card is: " : "That card changed: ") << detail << "\n";
    juce::StringArray named;
    for (const auto& track : quote.tracks) {
        const auto clean = track.replace("\r", " ").replace("\n", " ").replace("\"", "'").trim();
        if (clean.isNotEmpty())
            named.add("\"" + clean + "\"");
    }
    // The request names these tracks, so the context the model reads shows them with their real module ids.
    if (!named.isEmpty())
        block << "Tracks in that change: " << named.joinIntoString(", ") << "\n";
    if (!quote.sections.isEmpty())
        block << "Sections: " << quote.sections.joinIntoString("; ").replace("\r", " ").replace("\n", " ") << "\n";
    if (quote.use == Quote::Use::change)
        block << "Build on that change, not on the newest card.\n";
    else if (waiting)
        block << "Nothing of it is in the project yet. The question below may be about it; change nothing.\n";
    else
        block << "The question below is about that card; change nothing.\n";
    block << "[End reply context]\n";
    return block + userText;
}

/** What parse() found: the card title (empty for a waiting plan the user did not reply on) and the user's own words. */
struct Parsed {
    juce::String title;
    juce::String userText;
};

/** Reads a block build() made at the start of `text`; none when `text` does not start with one. */
inline std::optional<Parsed> parse(const juce::String& text) {
    static const juce::String kStart = "[Reply to earlier card: ";
    static const juce::String kEnd = "[End reply context]\n";
    static const juce::String kWaiting = "[Song plan waiting to be built: ";
    const bool waiting = text.startsWith(kWaiting);
    if (!waiting && !text.startsWith(kStart))
        return std::nullopt;
    const int endOfHeader = text.indexOfChar('\n');
    const int endMarker = text.indexOf(kEnd);
    if (endOfHeader < 0 || endMarker < endOfHeader || !text.substring(0, endOfHeader).endsWithChar(']'))
        return std::nullopt;
    Parsed parsed;
    if (!waiting)
        parsed.title = text.substring(kStart.length(), endOfHeader - 1);
    parsed.userText = text.substring(endMarker + kEnd.length());
    return parsed;
}

} // namespace synth::cardreply
