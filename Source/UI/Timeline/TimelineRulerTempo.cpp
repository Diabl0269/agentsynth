// TimelineRulerComponent's tempo and time signature flags: the chip at each place where one changes, its menu, and the
// editor popover. The class is declared in TimelineRulerComponent.h.

#include "TimelineRulerComponent.h"

#include "Transport/BarSpan.h"
#include "Transport/TransportService.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/KeyGlide/KeyedColourTween.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TempoChangeEditor.h"
#include "UI/Timeline/TimelineClockLabels.h"
#include "UI/Timeline/TransportReadout.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kChipFontHeight = 10.0f;
constexpr float kChipCharWidth = 5.6f;
constexpr float kChipPadX = 4.0f;
constexpr float kChipTop = 5.0f; // below the loop brace
constexpr float kChipNumberGap = 4.0f;
constexpr float kChipWashAlpha = 0.18f;
constexpr float kChipHoverWashAlpha = 0.34f;
// A ramp's flag starts with a slope glyph, so it reads apart from a jump at a glance.
constexpr float kRampGlyphWidth = 10.0f;
constexpr float kRampGlyphInset = 3.0f;
constexpr std::int64_t kRampGlyphKey = std::int64_t(1) << 48; // the glyph's own fade, clear of every flag's key
// Opacity travels in the colour tween's alpha channel.
constexpr TweenColour kShown{0.0f, 0.0f, 0.0f, 1.0f};
constexpr TweenColour kGone{};

juce::String chipText(const synth::TempoChange& change) {
    juce::String text;
    if (change.bpm > 0.0) {
        text = juce::String(change.bpm, 2);
        if (text.endsWith(".00"))
            text = text.dropLastCharacters(3);
        text += " bpm";
    }
    if (change.numerator > 0)
        text += (text.isEmpty() ? "" : "  ") + juce::String(change.numerator) + "/" + juce::String(change.denominator);
    return text;
}

// +1 when a ramp speeds up into `change`, -1 when it slows down, 0 for a jump or a meter-only change.
int rampSlope(const synth::TransportService& transport, const synth::TempoChange& change) {
    if (!change.ramp || change.bpm <= 0.0)
        return 0;
    const auto& map = transport.getTempoMap();
    const double from = map.segmentAtBeat(std::max(0.0, map.beatOf(change.position()) - 1e-6)).bpm;
    return change.bpm > from ? 1 : (change.bpm < from ? -1 : 0);
}
} // namespace

juce::Rectangle<float> TimelineRulerComponent::tempoChipBounds(synth::TempoPosition position, const juce::String& text,
                                                               float glyph) const {
    const auto& map = transport_->getTempoMap();
    float x = (float)mapBeatToX(map.beatOf(position)) + 3.0f;
    if (position.onBarLine()) {
        // After the bar's own number, or the clock time in its place, so the two read side by side.
        float numberWidth = (float)juce::String(position.bar + 1).length() * kRulerBarCharWidth;
        if (unitMix_.time() > 0.0f)
            numberWidth += unitMix_.time() *
                           (barClockWidth(map, mapPixelsPerBeat(), currentBeatsPerBar(), position.bar) - numberWidth);
        x += numberWidth + kChipNumberGap;
    }
    const float height = rulerLabelRowHeight(getHeight()) - kChipTop;
    const float width = 2.0f * kChipPadX + (float)text.length() * kChipCharWidth + glyph * kRampGlyphWidth;
    return {x, kChipTop, width, height};
}

std::vector<TimelineRulerComponent::TempoChip> TimelineRulerComponent::buildTempoChips() const {
    std::vector<TempoChip> chips;
    if (transport_ == nullptr || getWidth() <= 0)
        return chips;
    const auto& changes = transport_->getDocumentState().changes;
    for (int i = 0; i < changes.count; ++i) {
        const auto& change = changes.items[(size_t)i];
        const auto position = change.position();
        const auto text = chipText(change);
        const bool ramp = rampSlopes_.count(position) > 0;
        const float glyph = chipFade_->drawnAt(kRampGlyphKey + position.packed(), ramp ? kShown : kGone).a;
        const auto fading = fadingSlopes_.find(position);
        const int slope = ramp ? rampSlopes_.at(position) : (fading != fadingSlopes_.end() ? fading->second : 0);
        const auto bounds = tempoChipBounds(position, text, slope != 0 ? glyph : 0.0f);
        if (bounds.getRight() >= 0.0f && bounds.getX() <= (float)getWidth())
            chips.push_back({position, bounds, text, slope, slope != 0 ? glyph : 0.0f});
    }
    return chips;
}

std::vector<TimelineRulerComponent::TempoChip> TimelineRulerComponent::drawnTempoChips() const {
    auto chips = buildTempoChips();
    if (transport_ == nullptr || !chipsKnown_)
        return chips;
    chips.erase(std::remove_if(chips.begin(), chips.end(),
                               [this](const TempoChip& chip) { return knownChips_.count(chip.position) == 0; }),
                chips.end());
    for (auto& chip : chips)
        chip.alpha = chipFade_->drawnAt(chip.position.packed(), kShown).a;

    const auto addGone = [&](synth::TempoPosition position, const juce::String& text, const TweenColour& resting,
                             const std::map<synth::TempoPosition, int>& slopes) {
        const auto found = slopes.find(position);
        const int slope = found != slopes.end() ? found->second : 0;
        const float glyph = slope != 0 ? chipFade_->drawnAt(kRampGlyphKey + position.packed(), resting).a : 0.0f;
        chips.push_back({position, tempoChipBounds(position, text, glyph), text, slope, glyph,
                         chipFade_->drawnAt(position.packed(), resting).a});
    };
    const auto& changes = transport_->getDocumentState().changes;
    for (const auto& [position, text] : knownChips_)
        if (changes.at(position) == nullptr)
            addGone(position, text, kShown, rampSlopes_);
    for (const auto& [position, text] : leavingChips_)
        addGone(position, text, kGone, fadingSlopes_);
    // A flag that has faded out is not there, so it hides no label either.
    chips.erase(std::remove_if(chips.begin(), chips.end(), [](const TempoChip& chip) { return chip.alpha <= 0.0f; }),
                chips.end());
    return chips;
}

std::optional<synth::TempoPosition> TimelineRulerComponent::tempoChipAt(juce::Point<float> pos) const {
    const auto chips = buildTempoChips();
    for (auto it = chips.rbegin(); it != chips.rend(); ++it)
        if (it->bounds.contains(pos))
            return it->position;
    return std::nullopt;
}

std::map<synth::TempoPosition, juce::String> TimelineRulerComponent::currentChipTexts() const {
    std::map<synth::TempoPosition, juce::String> now;
    if (transport_ != nullptr) {
        const auto& changes = transport_->getDocumentState().changes;
        for (int i = 0; i < changes.count; ++i)
            now[changes.items[(size_t)i].position()] = chipText(changes.items[(size_t)i]);
    }
    return now;
}

std::map<synth::TempoPosition, int> TimelineRulerComponent::currentRampSlopes() const {
    std::map<synth::TempoPosition, int> ramps;
    if (transport_ != nullptr) {
        const auto& changes = transport_->getDocumentState().changes;
        for (int i = 0; i < changes.count; ++i)
            if (const int slope = rampSlope(*transport_, changes.items[(size_t)i]); slope != 0)
                ramps[changes.items[(size_t)i].position()] = slope;
    }
    return ramps;
}

void TimelineRulerComponent::adoptTempoChips() {
    chipsKnown_ = true;
    knownChips_ = currentChipTexts();
    rampSlopes_ = currentRampSlopes();
    leavingChips_.clear();
    fadingSlopes_.clear();
    repaint();
}

// Fades in a chip that appeared and fades out one that went, so an edit or an undo never pops one.
void TimelineRulerComponent::syncTempoChips() {
    chipsKnown_ = true;
    auto now = currentChipTexts();
    for (const auto& [position, text] : now) {
        leavingChips_.erase(position);
        if (knownChips_.find(position) == knownChips_.end())
            chipFade_->retarget(position.packed(), chipFade_->drawnAt(position.packed(), kGone), kShown);
    }
    if (!chipFade_->isAnimating())
        leavingChips_.clear();
    for (const auto& [position, text] : knownChips_)
        if (now.find(position) == now.end()) {
            leavingChips_[position] = text;
            chipFade_->retarget(position.packed(), chipFade_->drawnAt(position.packed(), kShown), kGone);
        }
    knownChips_ = std::move(now);
    syncRampGlyphs();
    repaint();
}

// A ramp's glyph fades in when a change starts to ramp and out when it stops, the flag widening and narrowing with it.
void TimelineRulerComponent::syncRampGlyphs() {
    auto ramps = currentRampSlopes();
    if (!chipFade_->isAnimating())
        fadingSlopes_.clear();
    for (const auto& [position, slope] : ramps)
        if (rampSlopes_.count(position) == 0) {
            const auto key = kRampGlyphKey + position.packed();
            fadingSlopes_.erase(position);
            chipFade_->retarget(key, chipFade_->drawnAt(key, kGone), kShown);
        }
    for (const auto& [position, slope] : rampSlopes_)
        if (ramps.count(position) == 0) {
            const auto key = kRampGlyphKey + position.packed();
            fadingSlopes_[position] = slope;
            chipFade_->retarget(key, chipFade_->drawnAt(key, kShown), kGone);
        }
    rampSlopes_ = std::move(ramps);
}

void TimelineRulerComponent::stepTempoChipFadesForTest(double ms) {
    chipFade_->forceAnimateForTest(true);
    chipFade_->stepForTest(ms);
}

void TimelineRulerComponent::paintTempoChips(juce::Graphics& g) const {
    if (transport_ == nullptr)
        return;
    auto colour = juce::Colour(0xffB48EF5);
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        colour = lf->getTheme().colors.hueViolet;
    g.setFont(juce::Font(juce::FontOptions(kChipFontHeight)));

    const auto draw = [&](juce::Rectangle<float> bounds, const juce::String& text, float alpha, bool lit, int slope,
                          float glyph) {
        if (alpha <= 0.0f)
            return;
        g.setColour(colour.withAlpha(alpha * (lit ? kChipHoverWashAlpha : kChipWashAlpha)));
        g.fillRoundedRectangle(bounds, 3.0f);
        g.setColour(colour.withAlpha(alpha));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 3.0f, 1.0f);
        if (slope != 0 && kRampGlyphWidth * glyph > kRampGlyphInset) {
            // The ramp's slope, the same way the lane draws it: down for slowing, up for speeding up.
            const auto area = bounds.withWidth(kRampGlyphWidth * glyph + kRampGlyphInset).reduced(kRampGlyphInset);
            const float top = area.getY(), bottom = area.getBottom();
            g.setColour(colour.withAlpha(alpha * glyph));
            g.drawLine(area.getX(), slope < 0 ? top : bottom, area.getRight(), slope < 0 ? bottom : top, 1.5f);
        }
        g.setColour(colour.withAlpha(alpha));
        g.drawText(text, bounds.withTrimmedLeft(kRampGlyphWidth * glyph).toNearestInt(), juce::Justification::centred,
                   false);
    };
    for (const auto& chip : drawnTempoChips())
        draw(chip.bounds, chip.text, chip.alpha, hoveredTempo_ == chip.position, chip.slope, chip.glyph);
}

void TimelineRulerComponent::setHoveredTempoChip(std::optional<synth::TempoPosition> position) {
    if (position == hoveredTempo_)
        return;
    hoveredTempo_ = position;
    applyHoverCursor();
    repaint();
}

bool TimelineRulerComponent::handleTempoMouseDown(const juce::MouseEvent& e) {
    pressedTempo_.reset();
    if (transport_ == nullptr || (e.mods.isCommandDown() && !e.mods.isPopupMenu()))
        return false;
    const auto chip = tempoChipAt(e.position);
    if (e.mods.isPopupMenu()) {
        const double beat = std::max(0.0, mapXToBeat((double)e.position.x));
        openTempoMenu(chip.value_or((int)transport_->getTempoMap().barAtBeat(beat)));
        return true;
    }
    pressedTempo_ = chip; // opens on release, so the popover never receives the rest of this click
    return chip.has_value();
}

void TimelineRulerComponent::openTempoMenu(synth::TempoPosition position) {
    // A menu needs a strip on screen: without one there is nowhere to put it, and it would hold the app modal.
    if (isShowing())
        buildRulerMenu(position).showMenuAsync(synth::ui::contextMenuOptionsAtPointer());
}

juce::PopupMenu TimelineRulerComponent::buildRulerMenu(synth::TempoPosition position) {
    juce::Component::SafePointer<TimelineRulerComponent> safeThis(this);
    const bool exists = transport_->getDocumentState().changes.at(position) != nullptr;
    const auto& map = transport_->getTempoMap();
    const auto at = " at bar " + synth::bars::positionText(map, map.beatOf(position), true);
    juce::PopupMenu menu;
    menu.addItem((exists ? "Edit tempo change" : "Tempo or time signature change") + at + "...", [safeThis, position] {
        if (safeThis != nullptr)
            safeThis->openTempoEditor(position);
    });
    if (exists)
        menu.addItem("Delete tempo change" + at, [safeThis, position] {
            if (safeThis != nullptr)
                safeThis->removeTempoChange(position);
        });
    menu.addSectionHeader("Ruler shows");
    for (const auto mode : {TimeDisplayMode::Bars, TimeDisplayMode::Time, TimeDisplayMode::Both})
        menu.addItem(timeDisplayModeName(mode), true, mode == displayMode_, [safeThis, mode] {
            if (safeThis != nullptr && safeThis->onTimeDisplayModeChosen)
                safeThis->onTimeDisplayModeChosen(mode);
        });
    return menu;
}

void TimelineRulerComponent::removeTempoChange(synth::TempoPosition position) {
    if (transport_ == nullptr)
        return;
    auto changes = transport_->getDocumentState().changes;
    changes.remove(position);
    transport_->setTempoChanges(changes);
    syncTempoChips();
}

void TimelineRulerComponent::openTempoEditor(synth::TempoPosition position) {
    if (transport_ == nullptr)
        return;
    auto editor = std::make_unique<TempoChangeEditor>(*transport_, position);
    editor->onDone = [safeThis = juce::Component::SafePointer<TimelineRulerComponent>(this),
                      safeEditor = juce::Component::SafePointer<juce::Component>(editor.get())] {
        if (safeThis != nullptr)
            safeThis->syncTempoChips();
        if (safeEditor != nullptr)
            if (auto* box = safeEditor->findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();
    };
    // Anchored on the change's own spot in the strip; one scrolled out of view points at the nearer edge.
    const int x = juce::jlimit(0, juce::jmax(0, getWidth() - 8),
                               (int)std::llround(mapBeatToX(transport_->getTempoMap().beatOf(position))));
    launchPopover(std::move(editor), localAreaToGlobal(juce::Rectangle<int>(x, 0, 8, getHeight())), this);
}

void TimelineRulerComponent::openTempoEditorAtPlayhead() {
    if (transport_ != nullptr)
        openTempoEditor((int)transport_->getTempoMap().barAtBeat(transport_->getPositionSnapshot().ppq));
}

} // namespace synth::ui
