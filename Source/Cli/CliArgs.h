#pragma once

#include <juce_core/juce_core.h>

// CliArgs.h: the command line of `agent-synth` (docs/ai/command-line.md), read into one request.
namespace synth::cli {

enum class Verb { help, version, patch, modules, schema, apply, tools, call };

struct CliArgs {
    Verb verb = Verb::help;
    juce::StringArray values; // what follows the command: ids, types, a file name, a tool name and its arguments
    bool json = false;
    bool replace = false;
    juce::String settingsDir; // empty: the app's own settings folder
    juce::String error;       // non-empty: the command line cannot be run
};

/** `args` is the command line without the program name. */
CliArgs parseCliArgs(const juce::StringArray& args);

/** What `agent-synth --help` prints. */
juce::String cliHelpText();

} // namespace synth::cli
