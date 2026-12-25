#include "ChatNameLinks.h"
#include "SelectionContext.h"
#include <algorithm>

namespace synth::namelinks {

// Concern: which runs of a reply's text are numbers of the points the user drew a box for. A bare digit is only a
// number when nothing around it makes it part of something else ("Filter 1", "bars 1-48", "1/4", "1.5", "50%").

namespace {
bool letterOrDigit(juce::juce_wchar c) { return juce::CharacterFunctions::isLetterOrDigit(c); }

bool isDigit(juce::juce_wchar c) { return c >= '0' && c <= '9'; }

// What right next to a digit makes it something other than a point's number.
bool joins(juce::juce_wchar c) { return letterOrDigit(c) || c == '-' || c == '/' || c == ':' || c == '%'; }

bool overlaps(const std::vector<Link>& links, int start, int end) {
    return std::any_of(links.begin(), links.end(),
                       [&](const Link& link) { return start < link.range.getEnd() && end > link.range.getStart(); });
}

// A digit right after a part's name and a space reads as part of that name ("Filter 1"), whatever the project calls it.
bool followsName(const std::vector<Link>& links, const juce::String& text, int digitAt) {
    return digitAt >= 2 && text[digitAt - 1] == ' ' && std::any_of(links.begin(), links.end(), [&](const Link& link) {
               return link.range.getEnd() == digitAt - 1;
           });
}

// Where the word before the digit that makes "Point 2" or "box 3" one link starts; -1 when there is none.
int wordStart(const juce::String& text, int digitAt) {
    if (digitAt < 2 || text[digitAt - 1] != ' ')
        return -1;
    for (const char* word : {"Point", "point", "Box", "box"}) {
        const juce::String w(word);
        const int start = digitAt - 1 - w.length();
        if (start >= 0 && text.substring(start, digitAt - 1) == w && (start == 0 || !letterOrDigit(text[start - 1])))
            return start;
    }
    return -1;
}
} // namespace

std::vector<Link> findPoints(const juce::String& text, const std::vector<int>& live, const std::vector<Link>& others) {
    std::vector<Link> links;
    for (int i = 0; i < text.length(); ++i) {
        const auto c = text[i];
        static_assert(selectionctx::kMaxPoints <= 9, "a point's number is one digit");
        if (c < '1' || c > (juce::juce_wchar)('0' + selectionctx::kMaxPoints) ||
            std::find(live.begin(), live.end(), (int)(c - '0')) == live.end())
            continue;
        const auto before = i > 0 ? text[i - 1] : juce::juce_wchar(' ');
        const auto after = i + 1 < text.length() ? text[i + 1] : juce::juce_wchar(' ');
        const bool dotAfter = after == '.' && i + 2 < text.length() && isDigit(text[i + 2]);
        const bool dotBefore = before == '.' && i >= 2 && isDigit(text[i - 2]);
        if (joins(before) || joins(after) || dotAfter || dotBefore)
            continue;
        const int start = wordStart(text, i);
        const int from = start >= 0 ? start : i;
        if (overlaps(others, from, i + 1) || overlaps(links, from, i + 1) || followsName(others, text, i))
            continue;
        links.push_back({{from, i + 1}, pointRef(c - '0')});
    }
    return links;
}

} // namespace synth::namelinks
