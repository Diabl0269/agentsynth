// Concern: the Takes button of a track header (docs/timeline/take-comping.md#the-lanes): making it on first use.
// Its slot is the layout unit's; what it shows and does is the take lanes' (TimelineTakeLanes).
#include "TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackTakesButton.h"

namespace synth::ui {

// Made when the take lanes first push a state into it, so a header on a track that cannot have take lanes pays nothing.
TrackTakesButton& TimelineTrackHeaderComponent::getTakesButton() noexcept {
    if (takesButton_ == nullptr)
        addChildComponent(*(takesButton_ = std::make_unique<TrackTakesButton>()));
    return *takesButton_;
}

} // namespace synth::ui
