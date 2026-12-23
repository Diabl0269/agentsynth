#pragma once

#include <cstdint>
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace synth::wordreply {

/** One reply to highlighted words: the words as they read, the message and character range they were taken from (the
 *  anchor of their mark, never an index) and what the user said about them. A saved or replayed chat keeps only
 *  `quote` and `reply`; its `sourceId` is 0 and its range empty. */
struct Item {
    std::int64_t sourceId = 0;
    juce::Range<int> range;
    juce::String quote;
    juce::String reply;
};

/** What one request carries: the replies and the words the user typed in the request field (which may be empty). */
struct Sent {
    std::vector<Item> items;
    juce::String field;
};

/** `text` on one line: every line break and control character a space, the ends trimmed. The block is read line by
 *  line, so a quote or a reply (arbitrary model output) can neither start a line of its own nor end the block. */
inline juce::String oneLine(const juce::String& text) {
    juce::String out;
    for (auto c = text.getCharPointer(); !c.isEmpty(); ++c) {
        const auto ch = *c;
        out += (ch < 32 || ch == 127 || ch == 0x2028 || ch == 0x2029 || ch == 0x85) ? juce::juce_wchar(' ') : ch;
    }
    return out.trim();
}

inline const juce::String& header() {
    static const juce::String text = "[Replies to quoted words]";
    return text;
}
inline const juce::String& endMarker() {
    static const juce::String text = "[End quoted replies]";
    return text;
}

/** The user's own words: each reply, then the request field; never a quote. Every routing decision reads this. */
inline juce::String ownWords(const std::vector<Item>& items, const juce::String& field) {
    juce::StringArray parts;
    for (const auto& item : items)
        parts.add(item.reply);
    parts.add(field);
    parts.removeEmptyStrings(true);
    return parts.joinIntoString("\n");
}

/** The text that goes to the model: a fixed block that names each quote and its reply, then `field`. No items leave
 *  `field` as it is. */
inline juce::String build(const std::vector<Item>& items, const juce::String& field) {
    if (items.empty())
        return field;
    juce::String block = header() + "\n";
    for (const auto& item : items)
        block << "Quote: \"" << oneLine(item.quote) << "\"\nReply: " << oneLine(item.reply) << "\n";
    block << endMarker() << "\n";
    return block + field;
}

/** What parse() found: the replies (quote and reply only) and the user's own request text. */
struct Parsed {
    std::vector<Item> items;
    juce::String field;
};

/** Reads a block build() made at the start of `text`, line by line from its top (a line of the user's own text after
 *  the end marker is never read); none when `text` does not start with one. */
inline std::optional<Parsed> parse(const juce::String& text) {
    const juce::String quoteHead = "Quote: \"";
    const juce::String replyHead = "Reply: ";
    int pos = 0;
    const auto nextLine = [&](juce::String& line) {
        if (pos > text.length())
            return false;
        const int end = text.indexOfChar(pos, '\n');
        line = text.substring(pos, end < 0 ? text.length() : end);
        pos = end < 0 ? text.length() + 1 : end + 1;
        return true;
    };
    juce::String line;
    if (!nextLine(line) || line != header())
        return std::nullopt;
    Parsed parsed;
    while (nextLine(line)) {
        if (line == endMarker()) {
            parsed.field = pos <= text.length() ? text.substring(pos) : juce::String();
            return parsed.items.empty() ? std::nullopt : std::optional<Parsed>(std::move(parsed));
        }
        if (!line.startsWith(quoteHead) || !line.endsWithChar('"') || line.length() < quoteHead.length() + 1)
            return std::nullopt;
        Item item;
        item.quote = line.substring(quoteHead.length(), line.length() - 1);
        if (!nextLine(line) || !line.startsWith(replyHead))
            return std::nullopt;
        item.reply = line.substring(replyHead.length());
        parsed.items.push_back(std::move(item));
    }
    return std::nullopt;
}

} // namespace synth::wordreply
