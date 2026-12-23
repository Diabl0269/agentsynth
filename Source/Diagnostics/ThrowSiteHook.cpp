// ThrowSiteHook.cpp -- a macOS-only helper dylib that remembers where each C++ exception was thrown.
//
// By the time an exception reaches AppApplication::unhandledException the stack has unwound, so the log could
// name only what(). dyld honours a `__DATA,__interpose` section in a dylib loaded at launch (not in the main
// executable), and that interposes __cxa_throw for every image, including throws inside libc++ itself (a locked
// std::mutex that was already destroyed). The hook records the thrown object and a backtrace per thread, then
// calls the real __cxa_throw (inside the interposing image the symbol resolves to the original, so no recursion).
// Plain C++ and libc only: it must stay loadable without JUCE.

#include <cstring>
#include <execinfo.h>
#include <typeinfo>

namespace {

constexpr int maxFrames = 64;

struct LastThrow {
    const void* thrown = nullptr;
    void* frames[maxFrames] = {};
    int count = 0;
};

thread_local LastThrow lastThrow;

} // namespace

extern "C" void __cxa_throw(void*, std::type_info*, void (*)(void*));

extern "C" __attribute__((noinline)) void agentsynth_cxa_throw_hook(void* thrown, std::type_info* type,
                                                                    void (*destructor)(void*)) {
    lastThrow.thrown = thrown;
    lastThrow.count = backtrace(lastThrow.frames, maxFrames);
    __cxa_throw(thrown, type, destructor);
    __builtin_unreachable();
}

// Copies the calling thread's last recorded frames. A non-null `thrown` that is not the recorded object means the
// record belongs to another exception, so nothing is returned rather than a wrong stack.
extern "C" __attribute__((visibility("default"))) int agentsynth_throw_site_frames(const void* thrown, void** out,
                                                                                   int max) {
    if (out == nullptr || max <= 0 || lastThrow.count <= 0)
        return 0;
    if (thrown != nullptr && thrown != lastThrow.thrown)
        return 0;
    const int n = lastThrow.count < max ? lastThrow.count : max;
    std::memcpy(out, lastThrow.frames, sizeof(void*) * static_cast<size_t>(n));
    return n;
}

struct InterposeEntry {
    const void* replacement;
    const void* original;
};

__attribute__((used)) static const InterposeEntry interposers[] __attribute__((section("__DATA,__interpose"))) = {
    {reinterpret_cast<const void*>(&agentsynth_cxa_throw_hook), reinterpret_cast<const void*>(&__cxa_throw)}};
