#include "EqClashLane.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr float kCorner = 4.0f;
constexpr float kBlockCorner = 2.0f;
constexpr float kBlockAlpha = 0.6f;
constexpr float kLeastBlock = 3.0f; // a one-bar clash of a long song still shows
constexpr float kLeastLabelGap = 40.0f;

juce::Font smallFont() { return synth::theme::AppLookAndFeel::uiFont(10.0f); }
} // namespace

EqClashPlacesPopover::Lane::Lane(const View& view)
    : view_(view) {
    setComponentID("eqClashLane");
    setInterceptsMouseClicks(false, false);
    setAccessible(false); // the rows say it
    for (size_t i = 0; i < view_.places.size(); ++i) {
        current_.push_back(std::make_unique<FadeAmount>(*this));
        current_.back()->snapTo(view_.current == (int)i);
    }
    stale_.snapTo(view_.stale);
}

void EqClashPlacesPopover::Lane::viewChanged() {
    for (size_t i = 0; i < current_.size(); ++i)
        current_[i]->setShown(view_.current == (int)i);
    stale_.setShown(view_.stale);
}

float EqClashPlacesPopover::Lane::xOf(double beat) const {
    return view_.endBeat > 0.0 ? (float)(juce::jlimit(0.0, 1.0, beat / view_.endBeat) * getWidth()) : 0.0f;
}

juce::Rectangle<int> EqClashPlacesPopover::Lane::laneArea() const {
    return getLocalBounds().withTrimmedTop(view_.sections.empty() ? 0 : kSectionRow).withHeight(kLane);
}

void EqClashPlacesPopover::Lane::setPlayhead(double beat) {
    const int x = beat <= view_.endBeat ? juce::jmin(juce::roundToInt(xOf(beat)), getWidth() - 1) : -1;
    if (x == playheadX_)
        return;
    const auto lane = laneArea();
    for (const int at : {playheadX_, x})
        if (at >= 0)
            repaint(lane.withX(at - 2).withWidth(5));
    playheadX_ = x;
}

void EqClashPlacesPopover::Lane::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto lane = laneArea().toFloat();
    if (!view_.sections.empty())
        paintSections(g);
    paintRuler(g);

    g.setColour(colors.bg0);
    g.fillRoundedRectangle(lane, kCorner);
    {
        juce::Graphics::ScopedSaveState state(g);
        juce::Path clip;
        clip.addRoundedRectangle(lane, kCorner);
        g.reduceClipRegion(clip);
        g.setColour(colors.border);
        for (const auto& section : view_.sections)
            if (section.startBeat > 0.0)
                g.fillRect(juce::Rectangle<float>(xOf(section.startBeat), lane.getY(), 1.0f, lane.getHeight()));
        const auto ink = colors.error.interpolatedWith(colors.textMuted, stale_.value());
        for (size_t i = 0; i < view_.places.size(); ++i) {
            const auto& place = view_.places[i];
            const float x = xOf(place.startBeat), lit = current_[i]->value();
            const juce::Rectangle<float> block(
                x, lane.getY() + 3.0f, juce::jmax(kLeastBlock, xOf(place.endBeat) - x - 1.0f), lane.getHeight() - 6.0f);
            g.setColour(ink.withMultipliedAlpha(kBlockAlpha + (1.0f - kBlockAlpha) * lit));
            g.fillRoundedRectangle(block, kBlockCorner);
            g.setColour(colors.textPrimary.withMultipliedAlpha(lit));
            g.drawRoundedRectangle(block.expanded(1.0f), kBlockCorner + 1.0f, 1.0f);
        }
    }
    g.setColour(colors.border);
    g.drawRoundedRectangle(lane.reduced(0.5f), kCorner, 1.0f);
    if (playheadX_ >= 0) {
        g.setColour(colors.accent);
        g.fillRect(juce::Rectangle<float>((float)juce::jlimit(0, getWidth() - 2, playheadX_ - 1), lane.getY(), 2.0f,
                                          lane.getHeight()));
    }
}

// A name that does not fit its section is cut short, and left out when not even its first letters would show.
void EqClashPlacesPopover::Lane::paintSections(juce::Graphics& g) const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    g.setFont(smallFont());
    g.setColour(colors.textMuted);
    for (const auto& section : view_.sections) {
        const float x = xOf(section.startBeat), width = xOf(section.endBeat) - x - 4.0f;
        const float wanted = juce::GlyphArrangement::getStringWidth(smallFont(), section.name);
        if (width >= juce::jmin(wanted, 24.0f))
            g.drawText(section.name, juce::Rectangle<float>(x, 0.0f, width, (float)kSectionRow),
                       juce::Justification::centredLeft, wanted > width);
    }
}

// Bars 1, 5, 9 and so on: the smallest step of 1, 2, 4, 8... bars whose numbers stand clear of each other.
void EqClashPlacesPopover::Lane::paintRuler(juce::Graphics& g) const {
    const auto bars = view_.map.barAtBeat(juce::jmax(0.0, view_.endBeat - 1.0e-6)) + 1;
    std::int64_t step = 1;
    while (step < bars && (float)getWidth() * (float)step / (float)juce::jmax<std::int64_t>(1, bars) < kLeastLabelGap)
        step *= 2;
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto row = getLocalBounds().removeFromBottom(kRuler).toFloat();
    g.setFont(smallFont());
    for (std::int64_t bar = 0; bar < bars; bar += step) {
        const float x = xOf(view_.map.beatOfBar(bar));
        const juce::String number(bar + 1);
        const float width = juce::GlyphArrangement::getStringWidth(smallFont(), number) + 2.0f;
        if (x + 3.0f + width > (float)getWidth())
            break;
        g.setColour(colors.border);
        g.fillRect(juce::Rectangle<float>(x, row.getY(), 1.0f, 5.0f));
        g.setColour(colors.textMuted);
        g.drawText(number, juce::Rectangle<float>(x + 3.0f, row.getY(), width, row.getHeight()),
                   juce::Justification::centredLeft, false);
    }
}

} // namespace synth::ui
