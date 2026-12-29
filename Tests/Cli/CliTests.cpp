// The command line tool without a server: what it reads from its arguments, how replies are printed, and what it says
// when it cannot ask the app anything (docs/ai/command-line.md).

#include "AI/Mcp/McpAccessKey.h"
#include "Cli/CliFormat.h"
#include "Cli/CliRun.h"
#include <gtest/gtest.h>

namespace synth {
namespace {

cli::CliArgs args(const juce::StringArray& words) { return cli::parseCliArgs(words); }

TEST(CliArgsTest, ReadsACommandItsValuesAndTheOptions) {
    const auto parsed = args({"apply", "bass.json", "--replace", "--json", "--settings-dir", "/tmp/x"});
    EXPECT_TRUE(parsed.error.isEmpty()) << parsed.error;
    EXPECT_EQ(parsed.verb, cli::Verb::apply);
    EXPECT_EQ(parsed.values, juce::StringArray{"bass.json"});
    EXPECT_TRUE(parsed.replace && parsed.json);
    EXPECT_EQ(parsed.settingsDir, "/tmp/x");
    EXPECT_EQ(args({"apply", "-"}).values, juce::StringArray{"-"});
    EXPECT_EQ(args({}).verb, cli::Verb::help);
    EXPECT_EQ(args({"patch", "--help"}).verb, cli::Verb::help);
    EXPECT_EQ(args({"--version"}).verb, cli::Verb::version);
}

TEST(CliArgsTest, RefusesWhatItCannotRun) {
    for (const auto& words : std::vector<juce::StringArray>{{"delete"},
                                                            {"apply"},
                                                            {"apply", "a", "b"},
                                                            {"schema", "x"},
                                                            {"patch", "--replace"},
                                                            {"apply", "a", "--replace", "--merge"},
                                                            {"--json"},
                                                            {"patch", "--token", "abc"},
                                                            {"--settings-dir"}})
        EXPECT_TRUE(args(words).error.isNotEmpty()) << words.joinIntoString(" ");
}

TEST(CliFormatTest, APatchIsOneLinePerModuleAndCableAndDropsNothing) {
    const auto text = cli::formatPatch(
        R"({"nodes":[{"id":1,"type":"Filter","params":{"cutoff":1200,"mode":"Low Pass","on":true},"name":"Lead"}],
            "connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":3}],"note":"big"})");
    EXPECT_TRUE(text.contains("  1  Filter name=Lead cutoff=1200 mode=\"Low Pass\" on=true\n")) << text;
    EXPECT_TRUE(text.contains("  1:0 -> 2:3\n")) << text;
    EXPECT_TRUE(text.contains("note: big")) << text;
    EXPECT_EQ(cli::formatPatch("not a patch"), "not a patch");
}

TEST(CliFormatTest, ModuleDetailsShowKindRangeAndChoices) {
    const auto text = cli::formatModules(
        R"({"modules":{"Filter":{"params":[{"id":"cutoff","kind":"float","min":20,"max":20000,"default":1000,
            "modulatable":true},{"id":"type","kind":"choice","choices":["LP","HP"],"default":"LP"}]}}})");
    EXPECT_TRUE(text.contains("Filter\n  cutoff  float 20..20000 default 1000, modulatable\n")) << text;
    EXPECT_TRUE(text.contains("  type  choice (LP, HP) default LP\n")) << text;
}

TEST(CliFormatTest, JsonOutputIsAlwaysJson) {
    EXPECT_EQ(cli::asJson(R"({"a":1})"), R"({"a":1})");
    EXPECT_EQ(juce::JSON::parse(cli::asJson("Applied as a merge."))["text"].toString(), "Applied as a merge.");
}

class CliOfflineTest : public ::testing::Test {
protected:
    juce::File directory{juce::File::createTempFile("clioffline")};
    juce::String token = juce::String::repeatedString("ab", 32);
    cli::CliEnvironment env;

    void SetUp() override {
        directory.createDirectory();
        env.keyFile = directory.getChildFile("agent-server-key.json");
        env.settingsFile = directory.getChildFile("app.settings");
    }
    void TearDown() override { directory.deleteRecursively(); }

    void saveKey(int port) { ASSERT_TRUE(mcp::saveAgentKey(env.keyFile, {token, 1, port})); }
    void saveSwitch(bool on) {
        env.settingsFile.replaceWithText(juce::String("<?xml version=\"1.0\"?><PROPERTIES><VALUE "
                                                      "name=\"agentServerEnabled\" val=\"") +
                                         (on ? "1" : "0") + "\"/></PROPERTIES>");
    }
    cli::CliResult run(const juce::StringArray& words) {
        const auto result = cli::runCli(cli::parseCliArgs(words), env);
        EXPECT_FALSE((result.out + result.err).contains(token)) << "the key was printed";
        EXPECT_FALSE(result.err.containsChar('\n')) << result.err;
        return result;
    }
    // A port with nothing listening on it.
    static int closedPort() {
        juce::StreamingSocket socket;
        socket.createListener(0, "127.0.0.1");
        return socket.getBoundPort();
    }
};

TEST_F(CliOfflineTest, SaysTheServerWasNeverOn) {
    const auto result = run({"patch"});
    EXPECT_EQ(result.exitCode, cli::kExitUnreachable);
    EXPECT_TRUE(result.err.contains("Preferences > AI")) << result.err;
}

TEST_F(CliOfflineTest, TellsTheSwitchBeingOffFromTheAppBeingClosed) {
    saveKey(closedPort());
    saveSwitch(false);
    const auto off = run({"patch"});
    EXPECT_EQ(off.exitCode, cli::kExitUnreachable);
    EXPECT_TRUE(off.err.contains("switched off")) << off.err;
    saveSwitch(true);
    const auto closed = run({"patch"});
    EXPECT_EQ(closed.exitCode, cli::kExitUnreachable);
    EXPECT_TRUE(closed.err.contains("not running")) << closed.err;
}

TEST_F(CliOfflineTest, BadInputIsSaidBeforeAnythingIsSent) {
    EXPECT_EQ(run({"apply", directory.getChildFile("none.json").getFullPathName()}).exitCode, cli::kExitBadInput);
    env.readStdin = [] { return juce::String("[1, 2]"); };
    EXPECT_EQ(run({"apply", "-"}).exitCode, cli::kExitBadInput);
    EXPECT_EQ(run({"patch", "filter"}).exitCode, cli::kExitBadInput);
    EXPECT_EQ(run({"call", "get_patch", "nonsense"}).exitCode, cli::kExitBadInput);
    EXPECT_EQ(run({"nope"}).exitCode, cli::kExitBadInput);
}

TEST_F(CliOfflineTest, HelpAndVersionNeedNoApp) {
    EXPECT_TRUE(run({"--help"}).out.contains("agent-synth apply"));
    EXPECT_EQ(run({"--version"}).exitCode, cli::kExitDone);
}

} // namespace
} // namespace synth
