# Single source of truth for the third-party dependency pins fetched via FetchContent.
#
# WHY THIS FILE EXISTS
# CI keys its `build/_deps` cache on hashFiles() of THIS FILE — see the "Cache FetchContent
# Dependencies" steps in .github/workflows/ci.yml and .github/workflows/build-artifacts.yml.
# Until Aug 2026 that cache was keyed on the whole of CMakeLists.txt + Tests/CMakeLists.txt,
# so every module that added a source line minted a brand-new ~350 MB cache entry per platform
# per workflow. CMakeLists.txt changed 10x in the first nine days of Aug 2026, which pushed the
# repo past GitHub's 10 GB cache budget and LRU-evicted every ccache entry along with it.
#
# build/_deps holds only the *fetched sources* of the dependencies below, so its cache key must
# depend only on the pins below. Adding a module must not invalidate it.
#
# RULE: every pin that changes the contents of build/_deps belongs here — and nothing else does.
# The FetchContent_Declare() calls read these variables, so the pins and the cache key can never
# drift apart.

set(SYNTH_JUCE_GIT_REPOSITORY "https://github.com/juce-framework/JUCE.git"
    CACHE STRING "JUCE upstream fetched via FetchContent")

# A plain variable, not CACHE: a cached pin keeps the value of the build dir's first configure, so after a
# JUCE bump an old build dir still fetched the old tag and failed to apply the new patches.
# Pinned to the commit of JUCE tag 9.0.3 (be29c81...), not the movable tag name, so a retagged or
# compromised upstream tag cannot change what we build. Bump: `git ls-remote <repo> refs/tags/<tag>`.
set(SYNTH_JUCE_GIT_TAG "be29c81492b6151c8ea8d14c840e1311963b3a83")

# FetchContent's PATCH_COMMAND for JUCE (cmake/patches/*.patch, docs/development/juce-patches.md). A patch
# changes build/_deps, so the workflows' deps cache keys hash the patch files too; a source dir given with
# FETCHCONTENT_SOURCE_DIR_JUCE skips this step and must already be patched.
set(SYNTH_JUCE_PATCH_COMMAND
    ${CMAKE_COMMAND} -DPATCH_FILE=${CMAKE_CURRENT_LIST_DIR}/patches/juce-vst3-context-menu.patch
    -P ${CMAKE_CURRENT_LIST_DIR}/ApplyJucePatch.cmake
    COMMAND ${CMAKE_COMMAND} -DPATCH_FILE=${CMAKE_CURRENT_LIST_DIR}/patches/juce-testmode-window-order.patch
    -P ${CMAKE_CURRENT_LIST_DIR}/ApplyJucePatch.cmake
    COMMAND ${CMAKE_COMMAND} -DPATCH_FILE=${CMAKE_CURRENT_LIST_DIR}/patches/juce-aggregate-null-clock.patch
    -P ${CMAKE_CURRENT_LIST_DIR}/ApplyJucePatch.cmake
    COMMAND ${CMAKE_COMMAND} -DPATCH_FILE=${CMAKE_CURRENT_LIST_DIR}/patches/juce-vblank-listener-removal.patch
    -P ${CMAKE_CURRENT_LIST_DIR}/ApplyJucePatch.cmake
    COMMAND ${CMAKE_COMMAND} -DPATCH_FILE=${CMAKE_CURRENT_LIST_DIR}/patches/juce-testmode-popup-pointer.patch
    -P ${CMAKE_CURRENT_LIST_DIR}/ApplyJucePatch.cmake
    COMMAND ${CMAKE_COMMAND} -DPATCH_FILE=${CMAKE_CURRENT_LIST_DIR}/patches/juce-button-popup-press.patch
    -P ${CMAKE_CURRENT_LIST_DIR}/ApplyJucePatch.cmake)

set(SYNTH_GOOGLETEST_URL "https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip"
    CACHE STRING "googletest archive fetched via FetchContent (test builds only)")

set(SYNTH_GOOGLETEST_URL_HASH "1f357c27ca988c3f7c6b4bf68a9395005ac6761f034046e9dde0896e3aba00e4"
    CACHE STRING "SHA-256 of SYNTH_GOOGLETEST_URL (v1.14.0 zip) — computed at pin time")

# Sparkle ships as a prebuilt .xcframework, not a CMake project — fetched only on APPLE (see
# CMakeLists.txt), so this adds ~15 MB to build/_deps on macOS only, well under the budget that
# made the CMakeLists-wide cache key a problem (see header comment above).
set(SYNTH_SPARKLE_URL "https://github.com/sparkle-project/Sparkle/releases/download/2.9.5/Sparkle-2.9.5.tar.xz"
    CACHE STRING "Sparkle (macOS auto-update) binary distribution fetched via FetchContent")

set(SYNTH_SPARKLE_SHA256 "015336b601493e05c237964954bff6191370003d94edefe663724c88840d73cc"
    CACHE STRING "SHA-256 of SYNTH_SPARKLE_URL — verified against the GitHub release asset at pin time")

# WinSparkle (Windows auto-update, P5-6) ships as a prebuilt binary distribution (headers, import
# lib, DLL, and its own signing CLI) rather than a CMake project — fetched only on WIN32 (see
# CMakeLists.txt), same "keep build/_deps cache key stable" rationale as the Sparkle pin above.
set(SYNTH_WINSPARKLE_URL "https://github.com/vslavik/winsparkle/releases/download/v0.9.4/WinSparkle-0.9.4.zip"
    CACHE STRING "WinSparkle (Windows auto-update) binary distribution fetched via FetchContent")

set(SYNTH_WINSPARKLE_SHA256 "6037df37fc263bd1650a1c4949681a9d40ffe991d01f35892a406cb5d103c976"
    CACHE STRING "SHA-256 of SYNTH_WINSPARKLE_URL — verified against the GitHub release asset at pin time")

# Signalsmith Stretch (loop time-stretch and pitch-shift, MIT) and Signalsmith Linear (the FFT/STFT it includes, MIT).
# Both are header-only; only the include directories are used (CMakeLists.txt), never their own CMake projects.
# 1.4.0 pins Linear 0.6.4. Tag commits: stretch a670068d9aeb64913331d5cc29337b19a457a7df, linear
# de55e6a50ffcf6f8f43f649692d94691c7025151 (checked at pin time with `gh api`).
set(SYNTH_SIGNALSMITH_STRETCH_GIT_REPOSITORY "https://github.com/Signalsmith-Audio/signalsmith-stretch.git"
    CACHE STRING "Signalsmith Stretch upstream fetched via FetchContent (headers only)")

set(SYNTH_SIGNALSMITH_STRETCH_GIT_TAG "a670068d9aeb64913331d5cc29337b19a457a7df"
    CACHE STRING "Signalsmith Stretch commit of release tag 1.4.0")

set(SYNTH_SIGNALSMITH_LINEAR_GIT_REPOSITORY "https://github.com/Signalsmith-Audio/linear.git"
    CACHE STRING "Signalsmith Linear upstream fetched via FetchContent (headers only)")

set(SYNTH_SIGNALSMITH_LINEAR_GIT_TAG "de55e6a50ffcf6f8f43f649692d94691c7025151"
    CACHE STRING "Signalsmith Linear commit of release tag 0.6.4")
