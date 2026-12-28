#pragma once

#include "Cli/CliArgs.h"
#include <functional>

// CliRun.h: one `agent-synth` command, from its arguments to what it prints and its exit code
// (docs/ai/command-line.md).
namespace synth::cli {

inline constexpr int kExitDone = 0;
inline constexpr int kExitRefused = 1;     // the app refused the request or the patch
inline constexpr int kExitBadInput = 2;    // the command line or the input file
inline constexpr int kExitUnreachable = 3; // never turned on, switched off or not running
inline constexpr int kExitKey = 4;         // the key expired or was not accepted
inline constexpr int kExitOther = 5;       // no reply, or one that could not be read

struct CliEnvironment {
    juce::File keyFile;      // the app's agent-server-key.json
    juce::File settingsFile; // the app's settings, read only, to tell "switched off" from "not running"
    std::function<juce::String()> readStdin;
    int timeoutMs = 70000; // the app gives a tool 60 s
};

struct CliResult {
    int exitCode = kExitDone;
    juce::String out; // the result, for stdout
    juce::String err; // one line, for stderr
};

/** The key is read from `env.keyFile` and never appears in the result. */
CliResult runCli(const CliArgs& args, const CliEnvironment& env);

} // namespace synth::cli
