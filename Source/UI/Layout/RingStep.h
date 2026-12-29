#pragma once

// RingStep.h: "the next stop, going round", shared by every bar whose Left/Right keys walk its controls and by a search
// list's highlight (docs/development/accessibility.md#arrows-go-round-in-a-bar).
namespace synth::ui {

/** The first reachable index after `from` in direction `step` (+1 or -1) over `count` items, going round past either
 *  end. `from` outside [0, count) means "before the first" (+1) or "after the last" (-1). `from` itself when it is the
 *  only reachable one; -1 when none is. */
template <typename Reachable>
int ringStep(int count, int from, int step, Reachable&& reachable) {
    if (count <= 0)
        return -1;
    const int start = from >= 0 && from < count ? from : (step > 0 ? -1 : count);
    for (int k = 1; k <= count; ++k) {
        const int i = (((start + step * k) % count) + count) % count;
        if (reachable(i))
            return i;
    }
    return -1;
}

} // namespace synth::ui
