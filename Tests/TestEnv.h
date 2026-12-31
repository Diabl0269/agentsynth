// Environment variables from a test, on every platform: setenv()/unsetenv() are POSIX-only and MSVC has neither, so a
// direct call compiles on macOS and Linux and breaks the Windows build. scripts/check-portable-env.sh flags one.
#pragma once

#include <cstdlib>
#include <string>

namespace synth::test {

#ifdef _WIN32
inline void setEnv(const char* name, const char* value) { _putenv_s(name, value); }
inline void clearEnv(const char* name) { _putenv_s(name, ""); }
#else
inline void setEnv(const char* name, const char* value) { setenv(name, value, 1); }
inline void clearEnv(const char* name) { unsetenv(name); }
#endif

/** Sets a variable while it lives, then clears it. */
class ScopedEnv {
public:
    ScopedEnv(const char* variable, const char* value)
        : name(variable) {
        setEnv(variable, value);
    }
    ~ScopedEnv() { clearEnv(name.c_str()); }
    ScopedEnv(const ScopedEnv&) = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;

private:
    std::string name;
};

} // namespace synth::test
