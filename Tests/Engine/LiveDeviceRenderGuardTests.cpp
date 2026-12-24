// Guards the host-state bug kind: no test renders a graph by hand while a real audio device also renders it.
//
// A Standalone AudioEngine that calls initialise() opens the real audio device and becomes its callback, so a test
// that then calls graph.processBlock / prepareToPlay or renderNextBlock itself has two threads rendering one graph.
// Such a file must call setAudioDeviceDisabled(true), use only Hosted engines, or carry the marker
// `// live-device-render-ok: <reason>`.

#include "../UI/SourceScan.h"
#include "TestPaths.h"
#include <gtest/gtest.h>
#include <juce_core/juce_core.h>
#include <regex>

TEST(TestsHygiene, NoTestRendersTheGraphByHandWhileTheRealDeviceRendersIt) {
    const juce::File root(TESTS_ROOT_DIR);
    ASSERT_TRUE(root.isDirectory());

    const std::regex comment(R"(//[^\n]*)");
    const std::regex initialise(R"(\.initialise\(\))");
    const std::regex byHand(R"((getGraph\(\)|\bgraph)\.(processBlock|prepareToPlay)\(|\.renderNextBlock\()");
    const std::regex standaloneEngine(R"(HostMode::Standalone|\bAudioEngine\s+\w+\s*(;|\{\s*\}|\(\s*\)))");

    int scanned = 0;
    std::string offenders;
    for (const auto& entry : root.findChildFiles(juce::File::findFiles, true, "*.cpp")) {
        if (entry.getFileName() == "LiveDeviceRenderGuardTests.cpp")
            continue;
        const std::string raw = entry.loadFileAsString().toStdString();
        ++scanned;
        // Stripping a line comment keeps its newline, so it cannot create these strings: a file whose raw text lacks
        // them needs no stripping.
        using synth::test::source_scan::mentionsAny;
        if (!mentionsAny(raw, {".initialise()"}) ||
            !mentionsAny(raw, {".processBlock(", ".prepareToPlay(", ".renderNextBlock("}))
            continue;
        const std::string text = std::regex_replace(raw, comment, ""); // comments never run
        const bool initialises = std::regex_search(text, initialise);
        const bool rendersByHand = std::regex_search(text, byHand);
        if (!initialises || !rendersByHand)
            continue;
        // A Standalone engine is one built with no mode, or with HostMode::Standalone.
        const bool standalone = std::regex_search(text, standaloneEngine);
        if (!standalone)
            continue;
        if (text.find("setAudioDeviceDisabled(true)") != std::string::npos ||
            raw.find("// live-device-render-ok:") != std::string::npos)
            continue;
        offenders += "\n  " + entry.getRelativePathFrom(root).toStdString();
    }
    EXPECT_GT(scanned, 100) << "the scan found almost no test files";
    EXPECT_TRUE(offenders.empty())
        << "These files initialise() a Standalone engine (opening the real audio device) and also render its graph "
           "by hand. Call engine.setAudioDeviceDisabled(true) before initialise(), or add "
           "`// live-device-render-ok: <reason>`:"
        << offenders;
}
