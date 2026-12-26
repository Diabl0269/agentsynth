#pragma once

// What the on-card layout editor outlines: one cell per control a card draws in a grid section, read
// from the card's plan (its widgets' real bounds), and the layout written back with those cells' free
// positions. docs/layout/module-card-layout.md#editing-a-layout.

#include "Modules/CardLayout.h"
#include "OnCardLayoutMath.h"
#include "OnCardSurface.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <utility>
#include <vector>

namespace synth {
class CardBody;
}

namespace synth::ui {

/** One control's cell: its widget and caption (one swap group shares a cell, shown by one member). */
struct OnCardCell {
    juce::String key; ///< The shown member's parameter id.
    juce::String caption;
    int section = -1;                   ///< Index into the plan's sections.
    std::vector<juce::String> paramIds; ///< Every member of the cell, shown or not.
    bool panelOnly = false;             ///< In the footer, a tab or the mode row: opens the options panel, never moves.
    bool band = false;                  ///< Between a face's port names (CardBodyItem::inBand): also panelOnly.
    bool lane = false;              ///< In a lane of the lane grid: snaps to a lane slot and nudges inside its cell.
    juce::Rectangle<int> rect;      ///< Caption and widget together, in card pixels.
    juce::Rectangle<int> widgetRel; ///< The widget's bounds relative to rect's top-left.
    juce::Rectangle<int> labelRel;  ///< The caption's, empty without one.
    juce::Rectangle<float>
        captionText;                  ///< The words the caption draws, relative to rect's top-left; empty without one.
    juce::Rectangle<float> widgetInk; ///< What the widget paints (dial, ticks, value box, pill) and a lane Sync button
                                      ///< at the end of its caption, relative to rect's top-left.
    juce::Component::SafePointer<juce::Component> widget;
    juce::Component::SafePointer<juce::Component> label;
    /** A component the card draws as part of this control though it is neither its widget nor its caption (a lane's
     *  Sync button), with its bounds relative to rect's top-left. It travels with the control. */
    struct Rider {
        juce::Component::SafePointer<juce::Component> comp;
        juce::Rectangle<int> rel;
    };
    std::vector<Rider> riders;

    /** Every component the control is made of that is still alive: widget, caption and riders. */
    std::vector<juce::Component*> parts() const;
    /** rect grown to hold the riders (card pixels): what a picture of the whole control covers. */
    juce::Rectangle<int> drawnRect() const;
};

/** The ink of `label`'s words (the bounds of the glyph outlines it draws), in the label's parent's coordinates;
 *  empty for an empty caption. */
juce::Rectangle<float> captionTextRect(juce::Label& label);

/** The bounds of the pixels `widget` paints (its dial and ticks, value box, pill or field, children included,
 *  whatever its alpha), in its parent's coordinates: the cell's box is wider than a knob, so only the ink says
 *  where the control is. The whole widget when it paints opaque, nothing when it paints nothing. */
juce::Rectangle<float> widgetInkRect(juce::Component& widget);

/** Every outlined cell of `card`, section by section in card order: shown controls of a visible section.
 *  The footer's, the mode row's and the selected tab's cells are `panelOnly`. A lane's Sync button has no cell: its
 * host's outline holds it, except on a card with Time and Tempo looks (`syncLooks`), whose tempoSync outline passes the
 * mouse on. */
std::vector<OnCardCell> collectCells(const OnCardSurface& card, bool syncLooks = false);

/** A view a grid section shows (its bounds on the card); views are not outlined, but keep their place. */
struct OnCardView {
    CardView view = CardView::Scope;
    juce::Rectangle<int> rect;
};

/** The views drawn in section `section` of `card` now. */
std::vector<OnCardView> collectViews(const OnCardSurface& card, int section);

/** Where section `section`'s cells may sit on a card `cardWidth` wide. */
oncard::Limits limitsFor(const synth::CardBody& body, int section, const synth::cardbody::BodyGeometry& g);

/** The rect `placed` gives cell `index`, else `fallback`. */
inline juce::Rectangle<int> placedRect(const std::vector<std::pair<int, juce::Rectangle<int>>>& placed, int index,
                                       juce::Rectangle<int> fallback) {
    for (const auto& [i, rect] : placed)
        if (i == index)
            return rect;
    return fallback;
}

/** The rect `cell` has while its widget is drawn where `drawn`, the same control on another layout, draws it. A cell is
 *  wider than its widget only where nothing stands beside it, so between two layouts the rects differ by more than the
 *  control moved: a glide goes from here, never from `drawn.rect`. */
juce::Rectangle<int> rectDrawnAs(const OnCardCell& cell, const OnCardCell& drawn);

/** `from` part-way (0..1) to `to`, the same control on another layout: its rect and, inside it, the widget, caption,
 *  riders and ink where they are then drawn, so an outline stays on a control whose width changes on the way. */
OnCardCell cellBetween(const OnCardCell& from, const OnCardCell& to, float t);

/** Moves the cell's widget and caption so the cell's top-left is `topLeft` (card pixels). */
void placeCell(const OnCardCell& cell, juce::Point<int> topLeft);

/** `layout` with a free position on every param item of `cells` (the cells of one section, at their
 *  `rect`) and on each of that section's `views`, relative to the section's content origin: x from
 *  `contentX`, y from `top`. */
CardLayout withCellPositions(CardLayout layout, const std::vector<OnCardCell>& cells,
                             const std::vector<OnCardView>& views, int contentX, int top);

/** `layout` with `key`'s row packed again after the control changed size from `before` (oncard::repackRow), from
 * `cells` as the card draws them now; nullopt when nothing moves: the same size, or a section the card flows itself. */
std::optional<CardLayout> repackedAfterResize(const OnCardSurface& card, const std::vector<OnCardCell>& cells,
                                              CardLayout layout, const juce::String& key, juce::Rectangle<int> before);

} // namespace synth::ui
