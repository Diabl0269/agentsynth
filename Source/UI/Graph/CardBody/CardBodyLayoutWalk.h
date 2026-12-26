#pragma once

// The card body's layout walk as free functions over a plan, shared by CardBody (live widgets) and
// CardBodyMeasure (a plan never built, so every widget is null and only apply = false is valid).

#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyPlan.h"
#include <optional>

namespace synth {

/** The width and height a freeform section gives one control of `kind` (caption included) in a section of
 *  `columns`; empty for a view, whose height is its factory's. */
juce::Point<int> cardBodyCellSize(CardBodyItem::Kind kind, int columns, const cardbody::BodyGeometry& g);
/** The same for `item`, whose XY pad may carry axis strips. */
juce::Point<int> cardBodyCellSize(const CardBodyItem& item, int columns, const cardbody::BodyGeometry& g);

/** `indices` (into plan.items) in card order, `columns` knobs per row; returns the y below them. */
int layoutCardBodyItems(const CardBodyPlan& plan, juce::AudioProcessor* module, const std::vector<int>& indices,
                        int columns, int y, const cardbody::BodyGeometry& g, bool apply);

/** Every shown section of `plan` but the footer, top to bottom (a tab group as its strip and its
 *  tallest tab); returns the y below them. */
int layoutCardBodySections(const CardBodyPlan& plan, juce::AudioProcessor* module, int y,
                           const cardbody::BodyGeometry& g, bool apply);
inline int layoutCardBodySections(const CardBodyPlan& plan, juce::AudioProcessor& module, int y,
                                  const cardbody::BodyGeometry& g, bool apply) {
    return layoutCardBodySections(plan, &module, y, g, apply);
}

/** The lane grid whose first lane is section `first` (CardBodyLanes.cpp): the lanes side by side from `y`, spare width
 *  shared evenly, a hairline between lanes; returns the y below it. */
int layoutCardBodyLanes(const CardBodyPlan& plan, juce::AudioProcessor* module, int first, int y,
                        const cardbody::BodyGeometry& g, bool apply);

/** The run of row sections that arranges itself by the card's width, whose first section is `first`
 *  (CardBodyFlow.cpp); returns the y below it. */
int layoutCardBodyFlow(const CardBodyPlan& plan, juce::AudioProcessor* module, int first, int y,
                       const cardbody::BodyGeometry& g, bool apply);
/** The free columns at the end of the last line of the body's closing run, whose bottom is `bottom` (what
 *  layoutCardBodySections returned); empty when the body ends in anything else or that line is full. */
juce::Rectangle<int> cardBodyFlowSpare(const CardBodyPlan& plan, int bottom, const cardbody::BodyGeometry& g);
/** How many columns such a run stands in on a card with this much content width: 1 to 3. */
int cardBodyFlowColumns(int contentWidth);

/** The mode row, section `section` (CardBodyLanes.cpp): its first control on the left, the others at the right end;
 *  returns the y below it. */
int layoutCardBodyModeRow(const CardBodyPlan& plan, juce::AudioProcessor* module, int section, int y,
                          const cardbody::BodyGeometry& g, bool apply);

/** The card width the plan's lane grid and mode row need (the lanes and their hairlines and clear space, or the mode
 *  row's selector and pills, plus the side margins, up to a multiple of 4), at least LayoutUtil::kSingleWidth; 0 for
 *  a plan with neither, which keeps the card's usual width. */
int cardBodyLaneWidthNeeded(const CardBodyPlan& plan);

/** A card chrome toggle that joins the footer row: its button (null when measuring) and its text. */
struct CardFooterExtra {
    juce::Component* widget = nullptr;
    juce::String text;
};

/** The footer row: the plan's footer items, then `extras`, left to right, wrapping when the card is
 *  too narrow; returns the y below it (`y` itself when there is nothing to show). */
int layoutCardBodyFooter(const CardBodyPlan& plan, const std::vector<CardFooterExtra>& extras, int y,
                         const cardbody::BodyGeometry& g, bool apply);

/** Takes a face's first `knobs` shown Macros knobs out of the body for the band between the port names. */
void markFaceBand(CardBodyPlan& plan, int knobs);
/** The height of that band's cells, captions included; 0 with none in it. */
int faceBandHeight(const CardBodyPlan& plan);
/** Places them side by side in the middle of `area`, none wider than its share. */
void layoutFaceBand(const CardBodyPlan& plan, juce::Rectangle<int> area, const cardbody::BodyGeometry& g);

/** The footer of a folded macro's face, whose only button is Poly: with no footer items of its own, `poly` takes the
 *  free end of the body's last line, at the bottom right, or a line of its own; returns the y below it. */
int layoutFaceFooter(const CardBodyPlan& plan, const std::optional<CardFooterExtra>& poly, int y,
                     const cardbody::BodyGeometry& g, bool apply);

} // namespace synth
