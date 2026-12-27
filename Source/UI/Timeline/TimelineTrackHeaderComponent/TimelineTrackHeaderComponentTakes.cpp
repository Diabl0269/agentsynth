// Concern: the Takes button of a track header (docs/timeline/take-comping.md#the-lanes): making it on first use and
// carving its slot out of the bottom row. What it shows and does is the take lanes' (TimelineTakeLanes).
#include "TimelineTrackHeaderComponent.h"
#include "TimelineTrackHeaderInternal.h"
#include "UI/Timeline/TrackTakesButton.h"

namespace synth::ui {

// Made when the take lanes first push a state into it, so a header on a track that cannot have take lanes pays nothing.
TrackTakesButton& TimelineTrackHeaderComponent::getTakesButton() noexcept {
    if (takesButton_ == nullptr)
        addChildComponent(*(takesButton_ = std::make_unique<TrackTakesButton>()));
    return *takesButton_;
}

namespace detail {

void layoutTakesButton(TrackTakesButton* button, juce::Rectangle<int>& row, int gap) {
    if (button == nullptr || !button->isVisible())
        return;
    const int height = juce::jmin(TrackShowModuleButton::kSize, row.getHeight());
    const int width = TrackTakesButton::preferredWidth(button->getTakeCount(), height);
    button->setBounds(row.removeFromRight(width).withSizeKeepingCentre(width, height));
    row.removeFromRight(gap);
}

} // namespace detail

} // namespace synth::ui
