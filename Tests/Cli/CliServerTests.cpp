// The command line tool against the real server over loopback: each command reaches its tool, an apply is one undo
// step, refusals and a wrong or expired key have their own exit codes, and the key is never printed.

#include "../TestWait.h"
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/Mcp/McpAccessKey.h"
#include "AI/Mcp/McpPatchTools.h"
#include "AI/Mcp/McpServerController.h"
#include "AppUndoManager.h"
#include "Cli/CliRun.h"
#include <atomic>
#include <gtest/gtest.h>
#include <map>
#include <thread>

namespace synth {
namespace {

constexpr const char* kSimpleSynth =
    R"({"nodes":[{"id":1,"type":"Oscillator"},{"id":2,"type":"Filter"},{"id":3,"type":"Audio Output"}],
        "connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0},
                        {"src":2,"srcPort":0,"dst":3,"dstPort":0}]})";

class CliServerTest : public ::testing::Test {
protected:
    juce::AudioProcessorGraph graph;
    AppUndoManager undoManager;
    AIIntegrationService ai{graph, &undoManager};
    juce::File keyFile{juce::File::createTempFile(".agentkey")};
    mcp::McpServerController controller{std::make_unique<mcp::McpPatchTools>(ai), "9.9.9", keyFile};
    juce::String stdinText = kSimpleSynth;

    void SetUp() override {
        graph.setPlayConfigDetails(0, 2, 44100.0, 512); // an Audio Output takes its channels from here
        juce::String error;
        ASSERT_TRUE(controller.setRunning(true, error)) << error;
    }
    void TearDown() override {
        juce::String error;
        controller.setRunning(false, error);
        keyFile.deleteFile();
    }

    // The tool blocks on the socket while the server answers on the message thread, so it runs beside a pumped loop.
    cli::CliResult run(const juce::StringArray& words) {
        cli::CliEnvironment env;
        env.keyFile = keyFile;
        env.readStdin = [this] { return stdinText; };
        cli::CliResult result;
        std::atomic<bool> done{false};
        std::thread client([&] {
            result = cli::runCli(cli::parseCliArgs(words), env);
            done = true;
        });
        while (!done)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        client.join();
        const auto key = mcp::loadAgentKey(keyFile);
        EXPECT_FALSE(key && (result.out + result.err).contains(key->token)) << "the key was printed";
        return result;
    }
};

TEST_F(CliServerTest, AppliesAPatchFromStandardInputAsOneUndoStepAndReadsItBack) {
    const auto applied = run({"apply", "-", "--replace"});
    EXPECT_EQ(applied.exitCode, cli::kExitDone) << applied.err;
    EXPECT_TRUE(applied.out.contains("3 modules and") && !applied.out.contains(" 0 cables")) << applied.out;
    const auto patch = run({"patch"});
    EXPECT_TRUE(patch.out.contains("Oscillator") && !patch.out.contains("Cables (0)")) << patch.out;
    EXPECT_TRUE(juce::JSON::parse(run({"patch", "--json"}).out)["nodes"].isArray());
    ASSERT_TRUE(undoManager.undo());
    EXPECT_EQ(graph.getNumNodes(), 0);
}

TEST_F(CliServerTest, ReadsAPatchFileAndTheReadCommandsAnswer) {
    const auto file = juce::File::createTempFile(".json");
    file.replaceWithText(kSimpleSynth, true, true); // UTF-16 with a mark, as PowerShell's > writes
    const auto applied = run({"apply", file.getFullPathName()});
    file.deleteFile();
    EXPECT_EQ(applied.exitCode, cli::kExitDone) << applied.err;
    EXPECT_TRUE(run({"modules"}).out.contains("Filter"));
    EXPECT_TRUE(run({"modules", "Filter"}).out.contains("cutoff  float"));
    EXPECT_TRUE(juce::JSON::parse(run({"schema"}).out).isObject());
    const auto tools = run({"tools"});
    EXPECT_TRUE(tools.out.contains("apply_patch") && tools.out.contains("one of merge, replace")) << tools.out;
    EXPECT_TRUE(run({"call", "get_patch", R"({"ids":[1]})"}).out.contains("\"nodes\""));
}

TEST_F(CliServerTest, ARefusalIsTheReasonOnOneLineAndChangesNothing) {
    stdinText = R"({"nodes":[{"id":1,"type":"Theremin"}],"connections":[]})";
    const auto refused = run({"apply", "-"});
    EXPECT_EQ(refused.exitCode, cli::kExitRefused);
    EXPECT_TRUE(refused.err.contains("Refused") && !refused.err.containsChar('\n')) << refused.err;
    EXPECT_TRUE(refused.out.isEmpty());
    EXPECT_EQ(graph.getNumNodes(), 0);
    EXPECT_EQ(run({"modules", "Theremin"}).exitCode, cli::kExitRefused);
    EXPECT_EQ(run({"call", "open_project"}).exitCode, cli::kExitRefused);
}

TEST_F(CliServerTest, AKeyTheAppDoesNotTakeOrThatRanOutHasItsOwnExitCode) {
    auto key = *mcp::loadAgentKey(keyFile);
    const auto good = key;
    key.token = juce::String::repeatedString("0", 64);
    ASSERT_TRUE(mcp::saveAgentKey(keyFile, key));
    const auto wrong = run({"patch"});
    EXPECT_EQ(wrong.exitCode, cli::kExitKey) << wrong.err;

    ASSERT_TRUE(mcp::saveAgentKey(keyFile, good));
    juce::String error;
    controller.setRunning(false, error);
    auto old = good;
    old.issuedMs = juce::Time::currentTimeMillis() - 24LL * 60 * 60 * 1000 + 3000; // runs out in 3 s
    ASSERT_TRUE(mcp::saveAgentKey(keyFile, old));
    controller.setLifetimeDays(1);
    ASSERT_TRUE(controller.setRunning(true, error)) << error;
    const auto expiry = mcp::agentKeyExpiryMs(old.issuedMs, 1);
    ASSERT_TRUE(test::waitUntil([expiry] { return juce::Time::currentTimeMillis() > expiry; }));
    const auto expired = run({"patch"});
    EXPECT_EQ(expired.exitCode, cli::kExitKey);
    EXPECT_TRUE(expired.err.contains("expired")) << expired.err;
}

// The commands name tools and arguments; the server declares them. A rename on the server's side fails here.
TEST_F(CliServerTest, EveryToolAndArgumentACommandUsesIsOneTheServerDeclares) {
    mcp::McpPatchTools tools{ai};
    const auto list = tools.listTools();
    const std::map<juce::String, juce::StringArray> used{{"get_patch", {"ids"}},
                                                         {"get_module_catalog", {"types"}},
                                                         {"get_patch_schema", {}},
                                                         {"apply_patch", {"patch", "mode"}}};
    for (const auto& [name, arguments] : used) {
        juce::var found;
        for (const auto& tool : *list.getArray())
            if (tool["name"].toString() == name)
                found = tool;
        ASSERT_TRUE(found.isObject()) << name;
        for (const auto& argument : arguments)
            EXPECT_TRUE(found["inputSchema"]["properties"].hasProperty(juce::Identifier(argument)))
                << name << " " << argument;
    }
}

} // namespace
} // namespace synth
