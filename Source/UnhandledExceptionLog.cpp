#include "UnhandledExceptionLog.h"
#include "UserSettings.h"
#include <juce_events/juce_events.h>

#if JUCE_MAC
#include <cxxabi.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#endif

namespace synth {

namespace {

juce::String currentThreadDescription() {
    if (juce::MessageManager::existsAndIsCurrentThread())
        return "the message thread";
    if (auto* thread = juce::Thread::getCurrentThread()) {
        const auto name = thread->getThreadName();
        return "thread " + (name.isNotEmpty() ? name : juce::String("unnamed"));
    }
    return "thread unnamed";
}

#if JUCE_MAC
constexpr int maxThrowSiteFrames = 64;
using ThrowSiteFramesFn = int (*)(const void*, void**, int);

// The recorder lives in libAgentSynthThrowSite, which only the app and test binaries link, so it is found at run
// time instead of linked into Core.
ThrowSiteFramesFn findThrowSiteRecorder() {
    return reinterpret_cast<ThrowSiteFramesFn>(dlsym(RTLD_DEFAULT, "agentsynth_throw_site_frames"));
}

bool isInsideThrowSiteHook(const Dl_info& info) {
    return info.dli_fname != nullptr && juce::String(info.dli_fname).contains("libAgentSynthThrowSite");
}

juce::String mainExecutableIdentity() {
    const auto* header = reinterpret_cast<const mach_header_64*>(_dyld_get_image_header(0));
    if (header == nullptr || header->magic != MH_MAGIC_64)
        return "?";
    juce::String uuid = "?";
    const auto* command = reinterpret_cast<const load_command*>(header + 1);
    for (uint32_t i = 0; i < header->ncmds; ++i) {
        if (command->cmd == LC_UUID) {
            const auto* u = reinterpret_cast<const uuid_command*>(command);
            uuid = juce::String::toHexString(u->uuid, 16, 0).toUpperCase();
            break;
        }
        command = reinterpret_cast<const load_command*>(reinterpret_cast<const char*>(command) + command->cmdsize);
    }
    return "uuid " + uuid + " load address 0x" +
           juce::String::toHexString(reinterpret_cast<juce::pointer_sized_int>(header));
}

juce::String describeFrame(int index, void* address) {
    Dl_info info{};
    juce::String image = "?";
    juce::String offset = "+0x0";
    juce::String symbol = "?";
    if (dladdr(address, &info) != 0) {
        if (info.dli_fname != nullptr)
            image = juce::File(juce::String::fromUTF8(info.dli_fname)).getFileName();
        offset = "+0x" + juce::String::toHexString(static_cast<juce::int64>(
                             reinterpret_cast<const char*>(address) - reinterpret_cast<const char*>(info.dli_fbase)));
        if (info.dli_sname != nullptr) {
            int status = 0;
            char* demangled = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status);
            symbol = juce::String::fromUTF8(status == 0 && demangled != nullptr ? demangled : info.dli_sname);
            std::free(demangled);
        }
    }
    return "  #" + juce::String(index) + " " + image + " " + offset + " " + symbol;
}
#endif

} // namespace

juce::String describeUnhandledException(const std::exception* e, const juce::String& sourceFile, int line) {
    const juce::String what = e != nullptr ? juce::String::fromUTF8(e->what()) : juce::String("unknown exception");
    return "Unhandled exception on " + currentThreadDescription() + ": " + what + " (caught at " +
           juce::File(sourceFile).getFileName() + ":" + juce::String(line) + ")";
}

std::vector<void*> throwSiteFrames(const std::exception* e) {
#if JUCE_MAC
    if (const auto recorder = findThrowSiteRecorder()) {
        void* frames[maxThrowSiteFrames];
        const int count = recorder(e, frames, maxThrowSiteFrames);
        if (count > 0)
            return std::vector<void*>(frames, frames + count);
    }
#else
    juce::ignoreUnused(e);
#endif
    return {};
}

juce::String describeThrowSite(const std::vector<void*>& frames) {
    if (frames.empty())
        return "throw site: not recorded";
#if JUCE_MAC
    juce::String text = "throw site (" + mainExecutableIdentity() + "):";
    size_t first = 0;
    Dl_info info{};
    while (first + 1 < frames.size() && dladdr(frames[first], &info) != 0 && isInsideThrowSiteHook(info))
        ++first;
    for (size_t i = first; i < frames.size(); ++i)
        text += "\n" + describeFrame(static_cast<int>(i - first), frames[i]);
    return text;
#else
    return "throw site: not recorded";
#endif
}

juce::File unhandledExceptionLogFile() {
    return userSettingsRootDirectory().getChildFile("logs").getChildFile("unhandled-exceptions.log");
}

void recordUnhandledException(const juce::File& logFile, const std::exception* e, const juce::String& sourceFile,
                              int line) noexcept {
    try {
        const auto text =
            describeUnhandledException(e, sourceFile, line) + "\n" + describeThrowSite(throwSiteFrames(e));
        juce::Logger::writeToLog(text);
        if (logFile != juce::File()) {
            logFile.getParentDirectory().createDirectory();
            logFile.appendText(juce::Time::getCurrentTime().toISO8601(true) + " " + text + "\n");
        }
    } catch (...) {
    }
}

} // namespace synth
