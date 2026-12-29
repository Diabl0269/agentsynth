// Concern: reading the command line and the help text. No files, sockets or JSON here.

#include "Cli/CliArgs.h"

namespace synth::cli {

namespace {

struct VerbRule {
    const char* name;
    Verb verb;
    int minValues;
    int maxValues;
};

constexpr int kAnyNumber = 1000;

constexpr VerbRule kVerbs[] = {
    {"help", Verb::help, 0, kAnyNumber},
    {"patch", Verb::patch, 0, kAnyNumber},
    {"modules", Verb::modules, 0, kAnyNumber},
    {"schema", Verb::schema, 0, 0},
    {"apply", Verb::apply, 1, 1},
    {"tools", Verb::tools, 0, 0},
    {"call", Verb::call, 1, 2},
};

CliArgs failed(CliArgs args, const juce::String& message) {
    args.error = message;
    return args;
}

} // namespace

CliArgs parseCliArgs(const juce::StringArray& args) {
    CliArgs parsed;
    juce::StringArray words;
    bool mergeAsked = false;
    for (int i = 0; i < args.size(); ++i) {
        const auto& arg = args[i];
        if (arg == "--help" || arg == "-h")
            return parsed;
        if (arg == "--version") {
            parsed.verb = Verb::version;
            return parsed;
        }
        if (arg == "--json")
            parsed.json = true;
        else if (arg == "--replace")
            parsed.replace = true;
        else if (arg == "--merge")
            mergeAsked = true;
        else if (arg == "--settings-dir") {
            if (++i >= args.size() || args[i].isEmpty())
                return failed(parsed, "--settings-dir needs a folder");
            parsed.settingsDir = args[i];
        } else if (arg.startsWith("--"))
            return failed(parsed, "unknown option " + arg);
        else
            words.add(arg);
    }
    if (words.isEmpty())
        return args.isEmpty() ? parsed : failed(parsed, "no command");

    const auto name = words[0];
    words.remove(0);
    for (const auto& rule : kVerbs) {
        if (name != rule.name)
            continue;
        parsed.verb = rule.verb;
        parsed.values = words;
        if (words.size() < rule.minValues || words.size() > rule.maxValues)
            return failed(parsed, "wrong number of arguments for " + name);
        if ((parsed.replace || mergeAsked) && rule.verb != Verb::apply)
            return failed(parsed, "--replace and --merge belong to apply");
        if (parsed.replace && mergeAsked)
            return failed(parsed, "choose --replace or --merge, not both");
        return parsed;
    }
    return failed(parsed, "unknown command " + name);
}

juce::String cliHelpText() {
    return "agent-synth: read and change the patch open in Agent Synth.\n"
           "Needs the app running with Settings > Preferences > AI > MCP server turned on.\n"
           "\n"
           "  agent-synth patch [ID...]        the open patch: modules and cables\n"
           "  agent-synth modules [TYPE...]    module types; with types, their parameters\n"
           "  agent-synth schema               the JSON schema of a patch\n"
           "  agent-synth apply FILE|-         add a patch (a file, or - for stdin) to the open one\n"
           "        --replace                  build the patch anew instead; one undo step either way\n"
           "  agent-synth tools                the server's tools and their arguments\n"
           "  agent-synth call TOOL [JSON|-]   call a tool with its arguments as JSON\n"
           "\n"
           "  --json                           print JSON instead of text\n"
           "  --settings-dir DIR               the settings folder of an app started with the same option\n"
           "\n"
           "A patch: {\"nodes\":[{\"id\":1,\"type\":\"Oscillator\",\"params\":{}}],\n"
           "          \"connections\":[{\"src\":1,\"srcPort\":0,\"dst\":2,\"dstPort\":0}]}\n"
           "In a merge, the id of a module already in the patch edits it.\n"
           "Exit codes: 0 done, 1 refused by the app, 2 bad input, 3 app not reachable, 4 key refused, 5 other.\n";
}

} // namespace synth::cli
