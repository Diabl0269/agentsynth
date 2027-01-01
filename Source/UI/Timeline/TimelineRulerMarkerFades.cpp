// TimelineRulerMarkerFades.cpp -- a song marker's flag and lane stem fade in when the marker appears (added, redone,
// brought back by an undo) and fade out when it goes, as the tempo flags do.
#include "UI/Timeline/TimelineRulerChipKeys.h"
#include "UI/Timeline/TimelineRulerComponent.h"

namespace synth::ui {

TimelineRulerComponent::ShownMarker TimelineRulerComponent::shownMarker(const synth::Marker& marker) const {
    ShownMarker shown{
        marker.beat, marker.text, juce::Colour(marker.colourArgb), {0.0f, markerFlagWidthFor(marker.text.length())}};
    const auto resting = flagResting_.find(marker.id.value | kMarkerPlaceKey);
    if (resting != flagResting_.end())
        shown.place = resting->second;
    return shown;
}

void TimelineRulerComponent::adoptMarkers() {
    knownMarkers_.clear();
    leavingMarkers_.clear();
    markerFade_->clear();
    if (doc_ != nullptr)
        for (const auto& marker : doc_->getMarkers())
            knownMarkers_[marker.id.value] = shownMarker(marker);
}

void TimelineRulerComponent::syncMarkerFades() {
    if (doc_ == nullptr)
        return;
    if (!markerFade_->isAnimating())
        leavingMarkers_.clear();
    std::map<std::int64_t, ShownMarker> now;
    for (const auto& marker : doc_->getMarkers()) {
        const auto id = marker.id.value;
        leavingMarkers_.erase(id);
        now[id] = shownMarker(marker);
        if (knownMarkers_.count(id) == 0)
            markerFade_->retarget(id, markerFade_->drawnAt(id, kFlagGone), kFlagShown);
    }
    for (const auto& [id, gone] : knownMarkers_)
        if (now.count(id) == 0) {
            leavingMarkers_[id] = gone;
            markerFade_->retarget(id, markerFade_->drawnAt(id, kFlagShown), kFlagGone);
        }
    knownMarkers_ = std::move(now);
    repaint();
}

std::vector<TimelineRulerComponent::MarkerStem> TimelineRulerComponent::drawnMarkerStems() const {
    std::vector<MarkerStem> stems;
    const auto add = [&](double beat, juce::Colour colour, float alpha) {
        if (alpha > 0.0f)
            stems.push_back({beat, colour.withMultipliedAlpha(alpha)});
    };
    if (doc_ != nullptr)
        for (const auto& marker : doc_->getMarkers())
            add(marker.beat, getDrawnMarkerColour(marker.id, juce::Colour(marker.colourArgb)),
                markerFade_->drawnAt(marker.id.value, kFlagShown).a);
    for (const auto& [id, gone] : leavingMarkers_)
        add(gone.beat, gone.colour, markerFade_->drawnAt(id, kFlagGone).a);
    return stems;
}

void TimelineRulerComponent::stepMarkerFadesForTest(double ms) {
    markerFade_->forceAnimateForTest(true);
    markerFade_->stepForTest(ms);
}

} // namespace synth::ui
