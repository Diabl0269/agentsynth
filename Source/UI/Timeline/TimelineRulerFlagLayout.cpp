// TimelineRulerComponent's flag row: which tempo flags and song markers are drawn where (TimelineRulerFlags.h does the
// geometry), how they ease to a new size, how a tempo flag is painted and what hovering one says. The class is declared
// in TimelineRulerComponent.h.

#include "TimelineRulerComponent.h"

#include "Transport/TransportService.h"
#include "UI/Layout/KeyGlide/KeyedColourTween.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/IconGlyphs.h"
#include "UI/Theme/ReadableText.h"
#include "UI/Timeline/TimelineRulerChipKeys.h"
#include "UI/Timeline/TimelineRulerFlags.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr float kChipFontHeight = 10.0f;
constexpr float kChipCharWidth = 5.6f;
constexpr float kChipPadX = 4.0f;
constexpr float kChipGlyphSize = 9.0f;
constexpr float kChipGlyphGap = 2.0f;
constexpr float kChipCorner = 4.0f;
constexpr float kChipWashAlpha = 0.20f;
constexpr float kChipHoverWashAlpha = 0.38f;
constexpr float kChipEdgeAlpha = 0.55f;
constexpr float kDashLength = 3.0f;
constexpr float kDashSpace = 2.0f;
constexpr double kStemContrast = 3.0;

constexpr float kChipTextPadding = kFlagStemWidth + 2.0f * kChipPadX; // all a flag takes besides its characters

FlagWidths tempoWidths(const juce::String& text) {
    FlagWidths widths;
    widths.text = kChipTextPadding + (float)text.length() * kChipCharWidth;
    widths.full = widths.text + kChipGlyphSize + kChipGlyphGap;
    widths.truncated = std::min(widths.text, kChipTextPadding + 3.0f * kChipCharWidth); // two characters and "..."
    return widths;
}

FlagWidths markerWidths(const juce::String& text) {
    FlagWidths widths;
    widths.full = widths.text = markerFlagWidthFor(text.length());
    widths.truncated = std::min(widths.full, 2.0f * kMarkerFlagPadX + 3.0f * kMarkerCharWidthPx);
    return widths;
}
} // namespace

struct TimelineRulerComponent::FlagItem {
    std::int64_t key = 0;
    float anchorX = 0.0f;
    bool tempo = true;
    synth::TempoPosition position{};
    synth::MarkerId marker;
    double beat = 0.0;
    juce::String text;
    FlagWidths widths;
    juce::Colour colour;
    float alpha = 1.0f;
    bool leaving = false;
};

// Every flag that stands on a beat now, in the order they are placed: by x, a tempo flag before a marker on its beat.
std::vector<TimelineRulerComponent::FlagItem> TimelineRulerComponent::flagItems(bool drawn) const {
    std::vector<FlagItem> items;
    if (transport_ != nullptr) {
        const auto& map = transport_->getTempoMap();
        const auto& changes = transport_->getDocumentState().changes;
        for (int i = 0; i < changes.count; ++i) {
            const auto& change = changes.items[(size_t)i];
            const auto position = change.position();
            // An edit the fades have not taken in yet does not show, so a repaint never flashes the finished state.
            if (drawn && chipsKnown_ && knownChips_.count(position) == 0)
                continue;
            FlagItem item;
            item.key = position.packed();
            item.position = position;
            item.anchorX = (float)mapBeatToX(map.beatOf(position));
            item.text = tempoFlagText(change);
            item.widths = tempoWidths(item.text);
            item.alpha = drawn ? chipFade_->drawnAt(item.key, kFlagShown).a : 1.0f;
            items.push_back(std::move(item));
        }
    }
    if (doc_ != nullptr)
        for (const auto& marker : doc_->getMarkers()) {
            FlagItem item;
            item.tempo = false;
            item.key = marker.id.value | kMarkerPlaceKey;
            item.marker = marker.id;
            // A drag in flight reports its preview beat: the flag under the pointer is what the drop commits.
            item.beat = marker.id == draggingMarker_ ? markerDragBeat_ : marker.beat;
            item.anchorX = (float)mapBeatToX(item.beat);
            item.text = marker.text;
            item.widths = markerWidths(item.text);
            item.alpha = drawn ? markerFade_->drawnAt(marker.id.value, kFlagShown).a : 1.0f;
            item.colour = colourGlide_->drawn(marker.id.value, juce::Colour(marker.colourArgb));
            items.push_back(std::move(item));
        }
    std::stable_sort(items.begin(), items.end(),
                     [](const FlagItem& a, const FlagItem& b) { return a.anchorX < b.anchorX; });
    return items;
}

std::vector<juce::Range<float>> TimelineRulerComponent::flagObstacles() const {
    std::vector<juce::Range<float>> owned;
    for (const auto& punch : buildPunchFlags())
        owned.push_back(punch.bounds.getHorizontalRange());
    std::sort(owned.begin(), owned.end(), [](auto a, auto b) { return a.getStart() < b.getStart(); });
    return owned;
}

std::vector<FlagPlace> TimelineRulerComponent::placeItems(const std::vector<FlagItem>& items,
                                                          const std::vector<juce::Range<float>>& obstacles) {
    std::vector<float> anchors;
    std::vector<FlagWidths> widths;
    for (const auto& item : items) {
        anchors.push_back(item.anchorX);
        widths.push_back(item.widths);
    }
    return placeFlags(anchors, widths, obstacles);
}

TimelineRulerComponent::FlagRow TimelineRulerComponent::layoutFlagRow(bool drawn) const {
    FlagRow row;
    if (getWidth() <= 0 || getHeight() <= 0)
        return row;
    auto items = flagItems(drawn);
    const auto obstacles = flagObstacles();
    auto places = placeItems(items, obstacles);
    if (drawn) {
        auto moving = places;
        std::vector<bool> arriving;
        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto shown = flagTween_->drawnAt(items[i].key, {places[i].offset, places[i].width});
            moving[i].offset = shown.x;
            moving[i].width = shown.y;
            arriving.push_back(items[i].alpha < 1.0f);
        }
        places = clearMovingFlags(moving, places, arriving, obstacles);
        addLeavingFlags(items, places);
        addLeavingMarkers(items, places);
    }
    fillFlagRow(row, items, places);
    return row;
}

// The flags of removed changes, fading out in whatever room the standing ones leave them.
void TimelineRulerComponent::addLeavingFlags(std::vector<FlagItem>& items, std::vector<FlagPlace>& places) const {
    if (transport_ == nullptr || !chipsKnown_)
        return;
    const auto& map = transport_->getTempoMap();
    const auto standing = places;
    const auto add = [&](synth::TempoPosition position, const juce::String& text, const TweenColour& resting) {
        FlagItem item;
        item.key = position.packed();
        item.position = position;
        item.anchorX = (float)mapBeatToX(map.beatOf(position));
        item.text = text;
        item.widths = tempoWidths(text);
        item.alpha = chipFade_->drawnAt(item.key, resting).a;
        if (item.alpha <= 0.0f)
            return;
        places.push_back(clearLeavingFlag({item.anchorX, 0.0f, item.widths.full}, standing));
        items.push_back(std::move(item));
    };
    const auto& changes = transport_->getDocumentState().changes;
    for (const auto& [position, text] : knownChips_)
        if (changes.at(position) == nullptr)
            add(position, text, kFlagShown);
    for (const auto& [position, text] : leavingChips_)
        add(position, text, kFlagGone);
}

// The flags of removed markers, fading out where they stood in whatever room the standing flags leave them.
void TimelineRulerComponent::addLeavingMarkers(std::vector<FlagItem>& items, std::vector<FlagPlace>& places) const {
    const auto standing = places;
    for (const auto& [id, gone] : leavingMarkers_) {
        FlagItem item;
        item.alpha = markerFade_->drawnAt(id, kFlagGone).a;
        if (item.alpha <= 0.0f)
            continue;
        item.tempo = false;
        item.leaving = true;
        item.marker = synth::MarkerId{id};
        item.beat = gone.beat;
        item.anchorX = (float)mapBeatToX(gone.beat);
        item.text = gone.text;
        item.widths = markerWidths(gone.text);
        item.colour = gone.colour;
        places.push_back(clearLeavingFlag({item.anchorX, gone.place.x, gone.place.y}, standing));
        items.push_back(std::move(item));
    }
}

void TimelineRulerComponent::fillFlagRow(FlagRow& row, const std::vector<FlagItem>& items,
                                         const std::vector<FlagPlace>& places) const {
    const float top = std::max(0.0f, rulerLabelRowHeight(getHeight()));
    const float height = std::min(kMarkerFlagHeight, (float)getHeight() - top);
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];
        const juce::Rectangle<float> bounds(places[i].left(), top, places[i].width, height);
        if (bounds.getRight() < 0.0f || std::min(bounds.getX(), item.anchorX) > (float)getWidth())
            continue;
        const auto content = flagContentFor(bounds.getWidth(), item.widths);
        const bool cut = content == FlagContent::Truncated;
        if (!item.tempo) {
            const auto shown =
                content == FlagContent::Marker ? juce::String()
                : cut ? truncatedFlagText(item.text, bounds.getWidth(), 2.0f * kMarkerFlagPadX, kMarkerCharWidthPx)
                      : item.text;
            row.markers.push_back({item.marker, item.beat, bounds, item.colour, item.text, shown, item.anchorX,
                                   item.alpha, item.leaving});
            continue;
        }
        TempoChip chip;
        chip.position = item.position;
        chip.bounds = bounds;
        chip.anchorX = item.anchorX;
        chip.text = item.text;
        chip.shown = content == FlagContent::Marker ? juce::String()
                     : cut ? truncatedFlagText(item.text, bounds.getWidth(), kChipTextPadding, kChipCharWidth)
                           : item.text;
        chip.glyph = content == FlagContent::Full;
        const bool ramp = rampSlopes_.count(item.position) > 0;
        chip.dash = chipFade_->drawnAt(kRampStemKey + item.position.packed(), ramp ? kFlagShown : kFlagGone).a;
        const auto fading = fadingSlopes_.find(item.position);
        chip.slope = ramp ? rampSlopes_.at(item.position) : fading != fadingSlopes_.end() ? fading->second : 0;
        chip.alpha = item.alpha;
        row.tempo.push_back(std::move(chip));
    }
}

// Eases every flag whose size or place beside its beat changed since the last look, from where it is drawn.
void TimelineRulerComponent::settleFlags() {
    const auto items = flagItems(false);
    const auto places = placeItems(items, flagObstacles());
    std::map<std::int64_t, juce::Point<float>> now;
    for (std::size_t i = 0; i < items.size() && getWidth() > 0; ++i) {
        const juce::Point<float> to{places[i].offset, places[i].width};
        now[items[i].key] = to;
        const auto before = flagResting_.find(items[i].key);
        if (before != flagResting_.end() && before->second != to)
            flagTween_->retarget(items[i].key, flagTween_->drawnAt(items[i].key, before->second), to);
    }
    flagResting_ = std::move(now);
}

void TimelineRulerComponent::viewChanged() {
    settleFlags();
    repaint();
}

void TimelineRulerComponent::resized() { settleFlags(); }

void TimelineRulerComponent::stepFlagMotionForTest(double ms) {
    flagTween_->forceAnimateForTest(true);
    flagTween_->stepForTest(ms);
}

// A pennant on its stem: square where it meets the stem, rounded at the other end. The stem is dashed where the tempo
// glides in and solid where it jumps, one cross-fading into the other.
void TimelineRulerComponent::paintTempoChips(juce::Graphics& g) const {
    if (transport_ == nullptr)
        return;
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto hue = colors.hueViolet;
    const auto stem = synth::theme::nudgeToContrast(hue, {colors.surface}, kStemContrast);
    g.setFont(juce::Font(juce::FontOptions(kChipFontHeight)));

    for (const auto& chip : drawnTempoChips()) {
        if (chip.alpha <= 0.0f)
            continue;
        const bool hovered = hoveredTempo_ == chip.position;
        const float lit = chipFade_->drawnAt(kHoverKey + chip.position.packed(), hovered ? kFlagShown : kFlagGone).a;
        const float wash = kChipWashAlpha + (kChipHoverWashAlpha - kChipWashAlpha) * lit;
        const auto body = chip.bounds.withTrimmedLeft(kFlagStemWidth);
        if (body.getWidth() > 0.0f) {
            juce::Path pennant;
            const float corner = std::min(kChipCorner, body.getWidth());
            pennant.addRoundedRectangle(body.getX(), body.getY(), body.getWidth(), body.getHeight(), corner, corner,
                                        false, true, false, true);
            g.setColour(hue.withAlpha(chip.alpha * wash));
            g.fillPath(pennant);
            g.setColour(stem.withAlpha(chip.alpha * kChipEdgeAlpha));
            g.strokePath(pennant, juce::PathStrokeType(1.0f));
        }
        paintChipStem(g, chip, stem);
        if (chip.shown.isEmpty())
            continue;
        const auto ink = synth::theme::nudgeToReadable(hue, {colors.surface.overlaidWith(hue.withAlpha(wash))})
                             .withMultipliedAlpha(chip.alpha);
        auto content = chip.bounds.withTrimmedLeft(kFlagStemWidth + kChipPadX);
        if (chip.glyph) {
            const auto area =
                content.removeFromLeft(kChipGlyphSize).withSizeKeepingCentre(kChipGlyphSize, kChipGlyphSize);
            synth::theme::paintGlyph(g, synth::theme::Glyph::Metronome, area, ink);
            content.removeFromLeft(kChipGlyphGap);
        }
        g.setColour(ink);
        g.drawText(chip.shown, content, juce::Justification::centredLeft, false);
    }
}

void TimelineRulerComponent::paintChipStem(juce::Graphics& g, const TempoChip& chip, juce::Colour colour) const {
    const float width = std::min(kFlagStemWidth, std::max(1.0f, chip.bounds.getWidth()));
    const float top = chip.bounds.getY();
    const float bottom = chip.bounds.getBottom();
    if (chip.dash < 1.0f) {
        g.setColour(colour.withAlpha(chip.alpha * (1.0f - chip.dash)));
        g.fillRect(chip.anchorX, top, width, bottom - top);
    }
    if (chip.dash > 0.0f) {
        g.setColour(colour.withAlpha(chip.alpha * chip.dash));
        for (float y = top; y < bottom; y += kDashLength + kDashSpace)
            g.fillRect(chip.anchorX, y, width, std::min(kDashLength, bottom - y));
    }
}

// The whole story of the flag under the pointer: its tempo, the tempo it glides here from, its time signature; a
// marker cut short names itself in full.
juce::String TimelineRulerComponent::getTooltip() {
    const auto dot = " " + juce::String::charToString(0x00b7) + " ";
    if (hoveredTempo_ && transport_ != nullptr)
        if (const auto* change = transport_->getDocumentState().changes.at(*hoveredTempo_)) {
            juce::StringArray parts;
            if (change->bpm > 0.0) {
                parts.add(tempoText(change->bpm) + " bpm");
                if (rampSlopes_.count(*hoveredTempo_) > 0) {
                    const auto& map = transport_->getTempoMap();
                    const double before = std::max(0.0, map.beatOf(*hoveredTempo_) - 1e-6);
                    parts.add("glides here from " + tempoText(map.segmentAtBeat(before).bpm));
                }
            }
            if (change->numerator > 0)
                parts.add(juce::String(change->numerator) + "/" + juce::String(change->denominator));
            return parts.joinIntoString(dot);
        }
    if (hoveredMarker_.isValid())
        for (const auto& flag : buildMarkerFlags())
            if (flag.id == hoveredMarker_ && flag.shown != flag.text)
                return flag.text;
    return juce::SettableTooltipClient::getTooltip();
}

juce::String TimelineRulerComponent::tempoText(double bpm) {
    const auto text = juce::String(bpm, 2);
    return text.endsWith(".00") ? text.dropLastCharacters(3) : text;
}

juce::String TimelineRulerComponent::tempoFlagText(const synth::TempoChange& change) {
    juce::String text = change.bpm > 0.0 ? tempoText(change.bpm) : juce::String();
    if (change.numerator > 0)
        text += (text.isEmpty() ? "" : " ") + juce::String(change.numerator) + "/" + juce::String(change.denominator);
    return text;
}

} // namespace synth::ui
