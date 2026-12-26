// TextLinkRoleGuardTests.cpp -- the guard of bug kind plain-text-button an action drawn as a bare coloured
// word. Every text button of Source/ names its role (TextLinkRole::Secondary or Primary), except the true links that
// leave the app, which are listed here. Shrink-only: a stale entry fails, and a juce::HyperlinkButton never returns.
#include "../SourceScan.h"
#include <filesystem>

namespace {

namespace scan = synth::test::source_scan;

// The files whose TextLinkButton is a true link (it opens a web page): the basic look, no pill.
const std::set<std::string>& trueLinkFiles() {
    static const std::set<std::string> files{
        "Source/UI/Settings/SoundPacks/SoundPackRow.h",                                   // View licence
        "Source/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabUsageStats.cpp", // What we collect
        "Source/UI/Chrome/UsageStatsPromptComponent.cpp",                                 // What we collect
    };
    return files;
}

// Where a TextLinkButton is declared or made: a member, a local, or a make_unique.
const std::regex& declaration() {
    static const std::regex re(
        R"((?:ui::)?TextLinkButton\s+\w+\s*(\{[^;]*\}|\([^;]*\))?\s*;|make_unique<[\w:]*TextLinkButton>)");
    return re;
}

// The text of the file and of its same-named header or source: a role given in the other half still counts.
std::string withSibling(const std::map<std::string, std::string>& texts, const std::string& file) {
    std::string text = texts.at(file);
    const auto dot = file.rfind('.');
    for (const char* ext : {".h", ".cpp"})
        if (const auto it = texts.find(file.substr(0, dot) + ext); it != texts.end() && it->first != file)
            text += it->second;
    return text;
}

} // namespace

TEST(TextLinkRoleGuard, EveryTextButtonNamesARoleUnlessItIsATrueLink) {
    const auto& texts = scan::sourceTexts();
    std::set<std::string> seenTrueLinks;
    for (const auto& [file, text] : texts) {
        if (file.rfind("Source/UI/Layout/TextLinkButton", 0) == 0)
            continue;
        if (!scan::mentionsAny(text, {"TextLinkButton"}) || !std::regex_search(text, declaration()))
            continue;
        if (trueLinkFiles().count(file) > 0) {
            seenTrueLinks.insert(file);
            continue;
        }
        EXPECT_NE(withSibling(texts, file).find("TextLinkRole::"), std::string::npos)
            << file << " makes a TextLinkButton with no role: a button is TextLinkRole::Secondary or Primary, and only "
            << "a link that opens a web page belongs in trueLinkFiles()";
    }
    for (const auto& file : trueLinkFiles())
        EXPECT_EQ(seenTrueLinks.count(file), 1u)
            << file << " no longer makes a TextLinkButton: remove it from the list";
}

TEST(TextLinkRoleGuard, NoHyperlinkButtonInTheApp) {
    for (const auto& [file, text] : scan::sourceTexts())
        EXPECT_EQ(text.find("HyperlinkButton"), std::string::npos)
            << file << " uses juce::HyperlinkButton: use TextLinkButton so every link looks and focuses the same";
}
