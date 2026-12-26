#include "ControllerLaneSet.h"
#include "Timeline/MidiControllers.h"

#include <algorithm>

namespace synth::ui {

namespace {
bool validShows(int shows) { return shows == ControllerLaneSet::kVelocity || synth::isClipController(shows); }
} // namespace

ControllerLaneSet::ControllerLaneSet(std::vector<Lane> lanes)
    : lanes_(std::move(lanes)) {}

std::optional<int> ControllerLaneSet::indexShowing(int shows) const {
    for (int i = 0; i < size(); ++i)
        if (lanes_[static_cast<size_t>(i)].shows == shows)
            return i;
    return std::nullopt;
}

// A swap rather than a refusal: a greyed "Velocity" item would say nothing about why, and moving the thing to where it
// was asked for is what the pick meant.
std::optional<int> ControllerLaneSet::pick(int index, int shows) {
    if (index < 0 || index >= size() || !validShows(shows))
        return std::nullopt;
    auto& lane = lanes_[static_cast<size_t>(index)];
    if (lane.shows == shows)
        return std::nullopt;
    const auto other = indexShowing(shows);
    if (other)
        lanes_[static_cast<size_t>(*other)].shows = lane.shows;
    lane.shows = shows;
    return other;
}

int ControllerLaneSet::nextToAdd(const std::vector<int>& preferred) const {
    if (!showsVelocity())
        return kVelocity;
    for (const int c : preferred)
        if (validShows(c) && !indexShowing(c))
            return c;
    for (int c = 0; c <= synth::kMaxClipController; ++c)
        if (!indexShowing(c))
            return c;
    return kVelocity; // every controller has a lane: unreachable in practice
}

int ControllerLaneSet::add(int shows, int height) {
    const bool taken = indexShowing(shows).has_value();
    lanes_.push_back({taken ? kVelocity : shows, height});
    const int index = size() - 1;
    if (taken) {
        lanes_.back().shows = nextToAdd({});
        pick(index, shows);
    }
    return index;
}

bool ControllerLaneSet::remove(int index) {
    if (index < 0 || index >= size() || size() <= 1)
        return false;
    lanes_.erase(lanes_.begin() + index);
    return true;
}

void ControllerLaneSet::setHeight(int index, int height) {
    if (index >= 0 && index < size())
        lanes_[static_cast<size_t>(index)].height = height;
}

juce::String ControllerLaneSet::toString() const {
    juce::StringArray items;
    for (const auto& lane : lanes_)
        items.add((lane.shows == kVelocity ? juce::String("v") : juce::String(lane.shows)) + ":" +
                  juce::String(lane.height));
    return items.joinIntoString(";");
}

ControllerLaneSet ControllerLaneSet::fromString(const juce::String& text, int minHeight) {
    ControllerLaneSet set;
    for (const auto& item : juce::StringArray::fromTokens(text, ";", "")) {
        const auto what = item.upToFirstOccurrenceOf(":", false, false).trim();
        const auto height = item.fromFirstOccurrenceOf(":", false, false).trim();
        if (what.isEmpty() || height.isEmpty() || !height.containsOnly("0123456789"))
            continue;
        int shows = kVelocity;
        if (what != "v") {
            if (!what.containsOnly("0123456789"))
                continue;
            shows = what.getIntValue();
        }
        if (!validShows(shows) || set.indexShowing(shows))
            continue;
        set.lanes_.push_back({shows, std::max(minHeight, height.getIntValue())});
    }
    return set;
}

} // namespace synth::ui
