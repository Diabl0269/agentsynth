#!/usr/bin/env bash
# An Xcode update removes the versioned SDK (MacOSX27.2.sdk) that a long-lived build folder cached as
# CMAKE_OSX_SYSROOT. CMake ignores it at the top level, but JUCE's nested juceaide configure still compiles
# against it and fails on TargetConditionals.h (FRO3200). Sourced by scripts/ci-local.sh.

# stale_sdk_drop_cache <build_dir>
#
# When a cache in <build_dir> names an SDK folder that no longer exists, removes the configure state so the
# next configure picks the current SDK. Fetched sources (_deps/*-src, *-subbuild) are kept.
stale_sdk_drop_cache() {
    local build_dir="$1" cache sysroot
    # The nested ones are JUCE's own configures (juceaide, the VST3 manifest helper); each keeps its own copy.
    for cache in "$build_dir/CMakeCache.txt" "$build_dir/_deps/juce-build/tools/CMakeCache.txt" \
        "$build_dir"/vst3_helpers/*/CMakeCache.txt; do
        [ -f "$cache" ] || continue
        sysroot="$(sed -n 's/^CMAKE_OSX_SYSROOT:[A-Z]*=//p' "$cache" | head -n 1)"
        # Only a full path can go missing; empty or a name like "macosx" is left to CMake.
        case "$sysroot" in /*) ;; *) continue ;; esac
        [ -d "$sysroot" ] && continue
        echo "ci-local: $sysroot no longer exists (Xcode update?); configuring $build_dir from scratch."
        rm -rf "$build_dir/CMakeCache.txt" "$build_dir/CMakeFiles" "$build_dir"/_deps/*-build "$build_dir/vst3_helpers" \
            "$build_dir"/.gate-configured-*
        return 0
    done
}
