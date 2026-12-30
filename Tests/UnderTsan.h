// UnderTsan.h -- true when the test binary is built with ThreadSanitizer, which runs code 10 to 50 times slower: a
// wall-clock budget says nothing there, and a deadline for real work needs more room.
#pragma once

#if defined(__SANITIZE_THREAD__)
#define SYNTH_TEST_UNDER_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define SYNTH_TEST_UNDER_TSAN 1
#endif
#endif

namespace synth::test {
#ifdef SYNTH_TEST_UNDER_TSAN
inline constexpr bool kUnderTsan = true;
#else
inline constexpr bool kUnderTsan = false;
#endif
} // namespace synth::test
