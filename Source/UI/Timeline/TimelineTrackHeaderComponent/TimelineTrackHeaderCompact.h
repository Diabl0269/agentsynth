// TimelineTrackHeaderCompact.h
//
// Private state of the one-row (short track) header layout, shared by the TimelineTrackHeaderComponent*.cpp units:
// the two-row <-> one-row fade, which bottom-row controls the track has, and the Unbound warning mark.
// docs/timeline/tracks.md#short-rows-use-one-row. Not registered as a CMake source -- header only.
#pragma once

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/TrackShowModuleButton.h"

#include <utility>
#include <vector>

namespace synth::ui::detail {

/** The warning mark that stands beside the name for the binding chip a short row hides. A real Tab stop that does what
 *  the chip does. */
class UnboundMark : public TrackShowModuleButton {
public:
    UnboundMark();
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
};

struct HeaderCompact {
    // Invisible: its visibility and alpha ARE the layout's progress from two rows (0) to one row (1).
    juce::Component proxy;
    synth::ui::FadeVisibility fade{&proxy};
    UnboundMark mark;

    // The kind badge is whole or gone, never half: these are its progress between the two, fading like the layout.
    juce::Component badgeProxy;
    synth::ui::FadeVisibility badgeFade{&badgeProxy};
    bool badgeDecided = false;

    /** How far the badge shows, told whether the row has room for all of it. The first answer lands at once. */
    float badgeShown(bool fits) {
        const bool first = !badgeDecided;
        badgeDecided = true;
        if (fits != badgeFade.isShown()) {
            if (first || synth::ui::prefersReducedMotion())
                badgeFade.snapTo(fits);
            else
                badgeFade.setShown(fits);
        }
        return badgeFade.progress();
    }
    bool decided = false; // the first layout with a real height lands at once

    // Whether the track has each bottom-row control. The control is shown when this holds AND the row is tall enough.
    bool binding = true, channel = true, voice = false, drum = false, freeze = false, show = true;

    // Each control's own focus setting, taken before the first time a short row drops it from the Tab order.
    std::vector<std::pair<juce::Component*, bool>> wantsFocus;
};

} // namespace synth::ui::detail
