#include "TimelineRulerFlags.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace synth::ui {

namespace {
// Only one beat is one place: its flags stand side by side. Beats merely close at this zoom each keep their own start,
// so no flag is pushed off its beat by a neighbour.
constexpr float kSamePlacePx = 0.01f;
constexpr float kNowhere = std::numeric_limits<float>::max();

// The first beat that is visibly later than `anchors[i]`.
float nextPlaceAfter(const std::vector<float>& anchors, std::size_t i) {
    for (std::size_t j = i + 1; j < anchors.size(); ++j)
        if (anchors[j] > anchors[i] + kSamePlacePx)
            return anchors[j];
    return kNowhere;
}

int flagsSharingPlaceAfter(const std::vector<float>& anchors, std::size_t i) {
    int count = 0;
    for (std::size_t j = i + 1; j < anchors.size() && anchors[j] <= anchors[i] + kSamePlacePx; ++j)
        ++count;
    return count;
}

float widthFor(float room, const FlagWidths& widths) {
    if (room >= widths.full)
        return widths.full;
    if (room >= widths.text)
        return widths.text;
    if (room >= widths.truncated)
        return room;
    return std::min(room, kFlagNarrowWidth);
}
} // namespace

FlagContent flagContentFor(float width, const FlagWidths& widths) noexcept {
    constexpr float kSlack = 0.01f;
    if (width + kSlack >= widths.full)
        return FlagContent::Full;
    if (width + kSlack >= widths.text)
        return FlagContent::Text;
    if (width + kSlack >= widths.truncated)
        return FlagContent::Truncated;
    return FlagContent::Marker;
}

juce::String truncatedFlagText(const juce::String& text, float width, float padding, float charWidth) {
    const int fits = (int)std::floor((width - padding) / charWidth + 0.01f) - 1; // one place is the ellipsis
    return text.substring(0, juce::jlimit(0, text.length(), fits)).trimCharactersAtEnd(" .") +
           juce::String::charToString(0x2026);
}

std::vector<FlagPlace> placeFlags(const std::vector<float>& anchors, const std::vector<FlagWidths>& widths,
                                  const std::vector<juce::Range<float>>& obstacles) {
    std::vector<FlagPlace> places;
    places.reserve(anchors.size());
    float taken = -kNowhere;
    for (std::size_t i = 0; i < anchors.size(); ++i) {
        const float next = nextPlaceAfter(anchors, i);
        // Only a flag sharing its beat with the one before stands beside it; any other starts on its own beat.
        const bool shares = i > 0 && anchors[i] <= anchors[i - 1] + kSamePlacePx;
        float left = shares ? std::min(std::max(anchors[i], taken + kFlagGap), next) : anchors[i];
        float limit = next - kFlagGap;
        for (const auto& owned : obstacles) {
            if (left >= owned.getStart() && left < owned.getEnd())
                left = owned.getEnd() + kFlagGap;
            else if (left < owned.getStart())
                limit = std::min(limit, owned.getStart() - kFlagGap);
        }
        const float reserve = (float)flagsSharingPlaceAfter(anchors, i) * (kFlagNarrowWidth + kFlagGap);
        float width = widthFor(limit - reserve - left, widths[i]);
        if (width < kFlagStemWidth) // beats closer together than a stem: the flag has exactly the gap
            width = kFlagStemWidth;
        width = juce::jlimit(0.0f, std::max(0.0f, next - left), width); // never over the next beat's stem
        places.push_back({anchors[i], left - anchors[i], width});
        taken = left + width;
    }
    return places;
}

std::vector<FlagPlace> clearMovingFlags(const std::vector<FlagPlace>& moving, const std::vector<FlagPlace>& resting,
                                        const std::vector<bool>& arriving,
                                        const std::vector<juce::Range<float>>& obstacles) {
    std::vector<float> anchors;
    anchors.reserve(moving.size());
    for (const auto& place : moving)
        anchors.push_back(place.anchorX);

    std::vector<FlagPlace> places = moving;
    float taken = -kNowhere;
    for (std::size_t i = 0; i < places.size(); ++i) {
        auto& place = places[i];
        const bool shares = i > 0 && anchors[i] <= anchors[i - 1] + kSamePlacePx;
        const float next = nextPlaceAfter(anchors, i);
        // Never pushed past the next beat: that flag starts on its own.
        const float left = std::max(place.left(), std::min(taken + (shares ? kFlagGap : 0.0f), next));
        float right = left + place.width;
        bool nextIsArriving = false;
        for (std::size_t j = i + 1; j < places.size() && anchors[j] <= next; ++j)
            nextIsArriving = nextIsArriving || (anchors[j] == next && arriving[j]);
        if (!nextIsArriving)
            right = std::min(right, std::max(resting[i].right(), next - kFlagGap));
        for (const auto& owned : obstacles)
            if (left < owned.getStart())
                right = std::min(right, owned.getStart() - kFlagGap);
        place.offset = left - place.anchorX;
        place.width = std::max(0.0f, right - left);
        taken = left + place.width;
    }
    return places;
}

FlagPlace clearLeavingFlag(FlagPlace leaving, const std::vector<FlagPlace>& placed) {
    float left = leaving.left();
    float right = leaving.right();
    for (const auto& other : placed) {
        if (other.left() <= left)
            left = std::max(left, other.right() + kFlagGap);
        else
            right = std::min(right, other.left() - kFlagGap);
    }
    leaving.offset = left - leaving.anchorX;
    leaving.width = std::max(0.0f, right - left);
    return leaving;
}

} // namespace synth::ui
