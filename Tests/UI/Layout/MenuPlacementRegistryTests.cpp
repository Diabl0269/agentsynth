// MenuPlacementRegistryTests.cpp -- where a menu opens: a menu a key opened anchors to the focused item, a menu the
// pointer opened opens at the pointer (docs/layout/card-popovers.md, "Menus"). Every showMenuAsync call in Source must
// build its options through contextMenuOptions* or name a target itself, so none falls back to a bare Options() that
// opens at the mouse whatever opened it; a `showMenu` hook must not ignore the area it is given; and nothing walks a
// temporary that is already gone (a menu iterator over a returned menu, a range-for through a returned snapshot).
#include "../SourceScan.h"
#include <gtest/gtest.h>
#include <map>
#include <regex>
#include <string>

namespace {

// Files whose showMenuAsync call receives options built by its caller or a helper, which the scan cannot see from the
// call. This list may only shrink: never add a file here, build the options with contextMenuOptions* instead.
const std::map<std::string, int> kOptionsBuiltElsewhere = {
    {"Source/UI/Timeline/AutomationLanes/AutomationLaneHeader/AutomationLaneHeaderMenu.cpp", 1},
    {"Source/UI/Timeline/AutomationLanes/Modulators/ModulatorRowEdits.cpp", 1},
    {"Source/UI/Timeline/TimelineSectionStrip/TimelineSectionStripVariations.cpp", 1},
};

std::map<std::string, int> callsWithoutPlacement() {
    static const std::regex target("contextMenuOptions|withTargetComponent|withTargetScreenArea");
    std::map<std::string, int> found;
    for (const auto& [file, text] : synth::test::source_scan::sourceTexts()) {
        for (size_t at = text.find("showMenuAsync("); at != std::string::npos;
             at = text.find("showMenuAsync(", at + 1)) {
            size_t end = at + 14;
            for (int depth = 1; end < text.size() && depth > 0; ++end)
                depth += (text[end] == '(') - (text[end] == ')');
            const size_t from = at > 800 ? at - 800 : 0;
            const std::string window = text.substr(from, end - from);
            if (!std::regex_search(window, target))
                ++found[file];
        }
    }
    return found;
}

const std::map<std::string, std::string>& testTexts() {
    static const std::map<std::string, std::string> cached = [] {
        const juce::File testsDir(TESTS_ROOT_DIR);
        juce::Array<juce::File> files;
        testsDir.findChildFiles(files, juce::File::findFiles, true, "*.cpp;*.h");
        std::map<std::string, std::string> texts;
        for (const auto& file : files)
            texts["Tests/" + file.getRelativePathFrom(testsDir).replaceCharacter('\\', '/').toStdString()] =
                synth::test::source_scan::stripComments(file.loadFileAsString().toStdString());
        return texts;
    }();
    return cached;
}

std::map<std::string, std::string> sourceAndTestTexts() {
    std::map<std::string, std::string> texts = synth::test::source_scan::sourceTexts();
    texts.insert(testTexts().begin(), testTexts().end());
    return texts;
}

// True when a range-for's header reaches through a returned snapshot pointer (`snapshot()->member`). The pointer is a
// temporary that dies before the loop body runs, so the loop walks memory another thread may already have freed.
bool walksATemporarySnapshot(const std::string& text) {
    if (!synth::test::source_scan::mentionsAny(text, {"napshot"}))
        return false;
    static const std::regex loop(R"(\bfor\s*\()");
    static const std::regex throughTemporary(R"([Ss]napshot\w*\s*\([^()]*\)\s*->)");
    for (std::sregex_iterator it(text.begin(), text.end(), loop), none; it != none; ++it) {
        const size_t from = (size_t)it->position() + (size_t)it->length();
        size_t end = from;
        for (int depth = 1; end < text.size() && depth > 0; ++end)
            depth += (text[end] == '(') - (text[end] == ')');
        const auto header = text.substr(from, end - from);
        if (header.find(';') == std::string::npos && std::regex_search(header, throughTemporary))
            return true;
    }
    return false;
}

} // namespace

TEST(MenuPlacementRegistry, EveryShowMenuAsyncNamesWhereItOpensOrIsOnTheShrinkOnlyList) {
    synth::test::source_scan::expectCountsMatch("showMenuAsync calls with no placement", callsWithoutPlacement(),
                                                kOptionsBuiltElsewhere, "MenuPlacementRegistryTests.cpp");
}

// Regression test for FRO1595: the card's map hook dropped the dot's area, so Return opened the menu at the mouse.
TEST(MenuPlacementRegistry, NoShowMenuHookIgnoresTheAreaItIsGiven) {
    const std::regex unnamedArea(R"(showMenu\s*=\s*\[[^\]]*\]\s*\([^)]*Rectangle<int>\s*\))");
    EXPECT_TRUE(synth::test::source_scan::countCallSites(unnamedArea, "", {"showMenu"}).empty())
        << "a showMenu hook must use its area (keyboard-opened: anchor to it) or take no area at all";
}

// Regression test for FRO309: a MenuItemIterator built over a menu a function returned read freed stack once the
// temporary died (ASAN stack-use-after-scope). The iterator keeps a reference, so bind the menu to a name first.
TEST(MenuPlacementRegistry, NoMenuItemIteratorWalksATemporaryMenu) {
    const std::regex overTemporary(R"(MenuItemIterator\s+\w+\s*[({]\s*[\w:]+\s*\()");
    for (const auto& [file, text] : sourceAndTestTexts())
        EXPECT_FALSE(synth::test::source_scan::mentionsAny(text, {"MenuItemIterator"}) &&
                     std::regex_search(text, overTemporary))
            << file << " walks a temporary menu: bind the menu to a named variable before iterating it";
}

TEST(MenuPlacementRegistry, NoRangeForReachesThroughATemporarySnapshot) {
    // The loop keyword is split off so this file's own samples do not match the scan.
    const std::string loop = "fo"
                             "r (const auto& x : ";
    EXPECT_TRUE(walksATemporarySnapshot(loop + "snapshot()->places) {}"));
    EXPECT_TRUE(walksATemporarySnapshot(loop + "index->snapshot()->entries) n++;"));
    EXPECT_TRUE(walksATemporarySnapshot(loop + "\n        index_.snapshot()\n            ->places)\n    use(x);"));
    EXPECT_FALSE(walksATemporarySnapshot(loop + "snap->places) use(index.snapshot()->scanning);"));
    EXPECT_FALSE(walksATemporarySnapshot(loop + "rig.snapshot().columns) {}"));

    for (const auto& [file, text] : sourceAndTestTexts())
        EXPECT_FALSE(walksATemporarySnapshot(text))
            << file << " walks a temporary snapshot: hold the snapshot in a named local before the loop";
}
