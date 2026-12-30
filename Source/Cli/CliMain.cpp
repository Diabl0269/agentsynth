// `agent-synth`: the command line client of the app's local agent server (docs/ai/command-line.md). This unit is only
// the process side: arguments, standard input and output, and where the app keeps its files.

#include "AI/Mcp/McpAccessKey.h"
#include "Cli/CliRun.h"
#include "UserSettings.h"
#include <iostream>
#if JUCE_WINDOWS
#include <fcntl.h>
#include <io.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <shellapi.h> // needs windows.h before it
#endif

namespace {

juce::StringArray commandLine([[maybe_unused]] int argc, [[maybe_unused]] char** argv) {
    juce::StringArray args;
#if JUCE_WINDOWS
    // argv is in the ANSI code page, which loses names outside it.
    int count = 0;
    if (auto* wide = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 1; i < count; ++i)
            args.add(juce::String(wide[i]));
        LocalFree(wide);
    }
#else
    for (int i = 1; i < argc; ++i)
        args.add(juce::String::fromUTF8(argv[i]));
#endif
    return args;
}

// Bytes as they come, so a UTF-16 or BOM-marked pipe (PowerShell) is decoded like a file.
juce::String readStandardInput() {
    juce::MemoryOutputStream bytes;
    char chunk[4096];
    while (std::cin.read(chunk, sizeof(chunk)) || std::cin.gcount() > 0)
        bytes.write(chunk, static_cast<size_t>(std::cin.gcount()));
    return juce::String::createStringFromData(bytes.getData(), static_cast<int>(bytes.getDataSize()));
}

void print(std::ostream& stream, const juce::String& text) {
    if (text.isEmpty())
        return;
    stream << text.toRawUTF8();
    if (!text.endsWithChar('\n'))
        stream << '\n';
}

} // namespace

int main(int argc, char** argv) {
#if JUCE_WINDOWS
    _setmode(_fileno(stdin), _O_BINARY);
    SetConsoleOutputCP(CP_UTF8);
#endif
    const auto args = synth::cli::parseCliArgs(commandLine(argc, argv));
    if (args.settingsDir.isNotEmpty())
        synth::setSettingsDirOverride(
            juce::File::getCurrentWorkingDirectory().getChildFile(args.settingsDir).getFullPathName());
    synth::cli::CliEnvironment env;
    env.keyFile = synth::mcp::defaultAgentKeyFile();
    env.settingsFile = synth::userSettingsOptions().getDefaultFile();
    env.readStdin = readStandardInput;
    const auto result = synth::cli::runCli(args, env);
    print(std::cout, result.out);
    print(std::cerr, result.err);
    return result.exitCode;
}
