// ClashPlacesPopoverFixture.h -- the popover with a track's clash places on a song of its own, for its tests and for
// the sweeps that build every popover.
#pragma once

#include "UI/ModuleViews/EQScan/EqClashPlacesPopover.h"

namespace synth::test {

/** `count` places of four bars, eight bars apart, in 120 bars with three sections; the second is the current one. */
inline synth::ui::EqClashPlacesPopover::View makeClashPlacesView(int count = 11) {
    synth::ui::EqClashPlacesPopover::View view;
    view.track = "Kick";
    view.edited = "Bass";
    view.map = synth::TempoMapData(120.0, 4, 4);
    view.endBeat = view.map.beatOfBar(120);
    for (int i = 0; i < count; ++i) {
        const std::int64_t first = 8 * i + 1;
        view.places.push_back({first, first + 3, view.map.beatOfBar(first - 1), view.map.beatOfBar(first + 3),
                               i == 0 ? 82.0f : 2100.0f, 0.8f});
    }
    if (count > 1)
        view.current = 1;
    view.sections = {{"Intro", 0.0, 64.0}, {"Verse", 64.0, 256.0}, {"Drop", 256.0, view.endBeat}};
    return view;
}

inline std::unique_ptr<synth::ui::EqClashPlacesPopover> makeClashPlacesPopover(int count = 11) {
    return std::make_unique<synth::ui::EqClashPlacesPopover>(
        makeClashPlacesView(count), [](const synth::ClashPlace&) {}, [] { return 100.0; });
}

} // namespace synth::test
