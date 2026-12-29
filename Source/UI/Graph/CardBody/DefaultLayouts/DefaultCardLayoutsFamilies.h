#pragma once

// The per-family registration functions DefaultCardLayouts::builtIn() calls, one per
// DefaultCardLayouts<Family>.cpp, and small builders that keep a hand-written layout short.
// docs/layout/module-card-layout.md#default-layouts.

#include "UI/Graph/CardBody/DefaultCardLayouts.h"

namespace synth {

void registerSourceCardLayouts(DefaultCardLayouts& defaults);
void registerEnvelopeCardLayouts(DefaultCardLayouts& defaults);
void registerFilterDynamicsCardLayouts(DefaultCardLayouts& defaults);
void registerEffectCardLayouts(DefaultCardLayouts& defaults);
void registerSequencerCardLayouts(DefaultCardLayouts& defaults);
void registerMacroCardLayouts(DefaultCardLayouts& defaults);

/** The show and grey rules of the Morph 4, 5 and 6 knobs, re-read when `alsoWatched` change too. */
std::vector<CardDimRule> morphDirectionRules(const juce::StringArray& alsoWatched);

namespace cardlayout {

inline CardParamItem param(const juce::String& paramId, CardWidget widget = CardWidget::Auto) {
    CardParamItem item;
    item.paramId = paramId;
    item.widget = widget;
    return item;
}

/** `item` captioned `text` instead of its parameter name (the full name stays in the caption's tooltip). */
inline CardParamItem labelled(CardParamItem item, const juce::String& text) {
    item.label = text;
    return item;
}

/** `item` shown only while `conditionParam`'s value is one of `is` (a swap with its neighbours). */
inline CardParamItem showWhen(CardParamItem item, const juce::String& conditionParam, juce::StringArray is) {
    item.when = CardCondition{conditionParam, std::move(is), CardConditionEffect::Show};
    return item;
}

/** `item` greyed out unless `conditionParam`'s value is one of `is`. */
inline CardParamItem dimUnless(CardParamItem item, const juce::String& conditionParam, juce::StringArray is) {
    item.when = CardCondition{conditionParam, std::move(is), CardConditionEffect::Dim};
    return item;
}

/** `item` placed under its lane's columns, centred on them (CardParamItem::underColumns). */
inline CardParamItem underColumns(CardParamItem item) {
    item.underColumns = true;
    return item;
}

inline CardViewItem view(CardView kind, bool open = true) { return CardViewItem{kind, open}; }

inline CardSection section(const juce::String& id, std::optional<juce::String> title, std::vector<CardItem> items,
                           int columns = CardSection::kDefaultColumns) {
    CardSection result;
    result.id = id;
    result.title = std::move(title);
    result.columns = columns;
    result.items = std::move(items);
    return result;
}

/** One tab of a tab strip: consecutive tab sections render as one strip, `title` on the tab. */
inline CardSection tab(const juce::String& id, const juce::String& title, std::vector<CardItem> items,
                       int columns = CardSection::kDefaultColumns) {
    auto result = section(id, title, std::move(items), columns);
    result.presentation = CardPresentation::Tab;
    return result;
}

/** A `row` section: its items side by side in one line under the header (wrapping only when the card is too narrow). */
inline CardSection rowSection(const juce::String& id, const juce::String& title, std::vector<CardItem> items) {
    auto result = section(id, title, std::move(items));
    result.presentation = CardPresentation::Row;
    return result;
}

/** One lane of a lane grid: consecutive lane sections form one grid, each a lane titled `title` (its roles, in order,
 *  joined with " · "; the id names the same roles joined with "-"). The last lane is `out`
 *  (CardSection::kOutLaneId). */
inline CardSection lane(const juce::String& id, const juce::String& title, std::vector<CardItem> items) {
    auto result = section(id, title, std::move(items));
    result.presentation = CardPresentation::Lane;
    return result;
}

/** `section` (a lane) with its knobs drawn small, stacked in the whole band from its top (CardSection::smallKnobs). */
inline CardSection smallKnobs(CardSection section) {
    section.smallKnobs = true;
    return section;
}

/** The Out lane (CardSection::kOutLaneId), last in a lane grid: the output stage as small knobs, in the order Mix, Pan,
 *  then the module's output control (`outputLevel` on an effect, `level` on a source, `makeupGain` on a compressor),
 *  only those the module has. */
inline CardSection outLane(std::vector<CardItem> items) {
    return lane(CardSection::kOutLaneId, "Out", std::move(items));
}

/** The mode row (CardSection::kModeRowId) above a lane grid: a switch on the left, small pills at the right end. */
inline CardSection modeRow(std::vector<CardItem> items) {
    return section(CardSection::kModeRowId, std::nullopt, std::move(items));
}

/** The footer row (CardSection::kFooterId): toggles as pills, a level as a horizontal fader. */
inline CardSection footer(std::vector<CardItem> items) {
    return section(CardSection::kFooterId, std::nullopt, std::move(items));
}

} // namespace cardlayout

} // namespace synth
