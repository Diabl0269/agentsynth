// Concern: the accent wash of the selected insert or send rows, and which rows an edit of one of them reaches.
#include "MixerRowWash.h"

#include "MixerStripText.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

MixerRowWash::MixerRowWash(juce::Component& list)
    : list_(list) {}

MixerRowWash::~MixerRowWash() = default;

// An edit rebuilds the list, and the panel hands the new rows the same selection: that one lands, so a wash never
// blinks out and back on a move or a bypass.
void MixerRowWash::setRange(int first, int last) {
    const bool several = first >= 0 && last > first;
    first_ = several ? first : -1;
    last_ = several ? last : -1;
    if (last_ >= (int)rows_.size())
        rows_.resize((size_t)last_ + 1);
    const bool land = std::exchange(landNext_, false);
    for (int row = 0; row < (int)rows_.size(); ++row) {
        auto& fade = rows_[(size_t)row];
        if (fade == nullptr && contains(row))
            fade = std::make_unique<FadeAmount>(list_);
        if (fade == nullptr)
            continue;
        if (land)
            fade->snapTo(contains(row));
        else
            fade->setShown(contains(row));
    }
}

void MixerRowWash::reset() {
    rows_.clear();
    first_ = last_ = -1;
    landNext_ = true;
}

std::pair<int, int> MixerRowWash::rowsActedOn(int row) const noexcept {
    return contains(row) ? std::pair<int, int>{first_, last_} : std::pair<int, int>{row, row};
}

float MixerRowWash::amount(int row) const {
    return row >= 0 && row < (int)rows_.size() && rows_[(size_t)row] != nullptr ? rows_[(size_t)row]->value() : 0.0f;
}

void MixerRowWash::paint(juce::Graphics& g, int row, juce::Rectangle<int> area) const {
    const float shown = amount(row);
    if (shown <= 0.0f)
        return;
    g.setColour(synth::theme::themeOf(list_).colors.accent.withAlpha(kSelectionWashAlpha * shown));
    g.fillRect(area);
}

juce::Colour MixerRowWash::readable(juce::Colour text, int row) const {
    const auto plain = readableOnStrip(list_, text);
    const float shown = amount(row);
    if (shown <= 0.0f)
        return plain;
    const auto wash = synth::theme::themeOf(list_).colors.accent.withAlpha(kSelectionWashAlpha);
    return plain.interpolatedWith(readableOnStrip(list_, text, wash), shown);
}

} // namespace synth::ui
