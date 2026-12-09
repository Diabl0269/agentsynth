// The app's words use no em dash: no string literal or character code in Source/ may spell one (comments may).
#include "../SourceScan.h"

TEST(NoEmDash, NoSourceStringSpellsAnEmDash) {
    // The UTF-8 bytes themselves, the same bytes as hex escapes, the code point as an escape, or as a number.
    const std::string bytes = juce::String::fromUTF8("\xe2\x80\x94").toStdString();
    const std::string x = R"(\\x)"; // a backslash and an x, as a regex
    const std::regex emDash(bytes + "|" + x + "[Ee]2" + x + "80" + x + R"(94|\\u2014|\b0x2014\b)");
    for (const auto& [file, text] : synth::test::source_scan::sourceTexts()) {
        for (std::sregex_iterator it(text.begin(), text.end(), emDash), end; it != end; ++it) {
            const auto at = (size_t)it->position(0);
            const auto from = text.rfind('\n', at);
            ADD_FAILURE() << file << " has an em dash in: "
                          << text.substr(from == std::string::npos ? 0 : from + 1, text.find('\n', at) - from - 1);
        }
    }
}
