// EqClashLane.h -- the song drawn small in the clash popover: its sections, the clashing stretches, the playhead and
// the bar numbers under them.
#pragma once

#include "EqClashPlacesPopover.h"

namespace synth::ui {

class EqClashPlacesPopover::Lane : public juce::Component {
public:
    explicit Lane(const View& view);

    /** Call after the view's current place or staleness changed. */
    void viewChanged();
    /** Repaints only when it falls on another pixel. */
    void setPlayhead(double beat);
    int getPlayheadX() const noexcept { return playheadX_; }
    int heightNeeded() const { return (view_.sections.empty() ? 0 : kSectionRow) + kLane + kRuler; }

    void paint(juce::Graphics& g) override;

    static constexpr int kSectionRow = 15;
    static constexpr int kLane = 20;
    static constexpr int kRuler = 15;

private:
    float xOf(double beat) const;
    juce::Rectangle<int> laneArea() const;
    void paintSections(juce::Graphics& g) const;
    void paintRuler(juce::Graphics& g) const;

    const View& view_;
    int playheadX_ = -1;
    std::vector<std::unique_ptr<FadeAmount>> current_; // per place, how far it is lit as the current one
    FadeAmount stale_{*this};
};

} // namespace synth::ui
