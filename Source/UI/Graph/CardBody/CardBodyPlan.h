#pragma once

#include "Modules/CardLayout.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

namespace synth {

/** One thing a card body shows: a parameter's widget or a view. */
struct CardBodyPlan;

struct CardBodyItem {
    /** The widget drawn; each kind lays out as its own run (CardBodyLayout.cpp). */
    enum class Kind {
        Choice,
        Knob,
        Toggle,
        View,
        KnobLarge,
        FaderV,
        FaderH,
        Segmented,
        Stepper,
        FaderVLong,
        XYPad,
        Button
    };
    /** A vertical fader, short or long. */
    static constexpr bool isVerticalFader(Kind kind) { return kind == Kind::FaderV || kind == Kind::FaderVLong; }

    Kind kind = Kind::Knob;
    juce::RangedAudioParameter* param = nullptr; ///< Null for a view.
    /** The processor that owns `param`, which the item's conditions, dim rules and per-widget extras read. A body's own
     *  module for every item of a single module's card; the member's for an item of a face. Null for a view. */
    juce::AudioProcessor* module = nullptr;
    /** The graph node of `module`; invalid = the body's own (the card's node). */
    juce::AudioProcessorGraph::NodeID node;
    /** A face item only: the layout's `node` string it was resolved from. With `param`'s id it is the item's key, so
     * two members that share a parameter id stay two items. Empty for a single module's item. */
    juce::String faceNode;
    CardView view = CardView::Scope;           ///< Meaningful for a view only.
    CardWidget widgetAsked = CardWidget::Auto; ///< The widget the layout item names (Auto when none).
    /** An XY pad only: the parameter its vertical axis drives (`param` drives the horizontal one). */
    juce::RangedAudioParameter* partner = nullptr;
    /** A Button only: held (on while pressed) instead of toggling. */
    bool momentary = false;
    int span = 1; ///< How many mode row cells a swap member runs over while the others are empty.
    /** Stands in an XY pad as its vertical axis: no widget, no cell and no More-row entry of its own. */
    bool consumed = false;
    juce::Component* widget = nullptr;        ///< Null until built, and always in a measure-only plan.
    juce::Component* label = nullptr;         ///< The caption above a knob or choice; null otherwise.
    std::optional<juce::String> caption;      ///< The layout's label override; nullopt = the parameter's name.
    std::optional<CardCondition> when;        ///< The layout item's condition; nullopt = none.
    std::optional<juce::Point<int>> at;       ///< The layout item's free position; nullopt = flows.
    std::optional<juce::Point<int>> nudge;    ///< The layout item's lane nudge; nullopt = none.
    std::optional<juce::Range<double>> range; ///< The layout item's narrowed range; nullopt = the full one.
    int section = -1;                         ///< Index into CardBodyPlan::sections; -1 = More or unplaced.
    int swapGroup = -1;                       ///< Index into CardBodyPlan::swapGroups; -1 = none.
    /** Where else the item sits: one parameter named again in a section that is the other look of the same
     *  alternative group (the ADSR's Sustain, which has no note division, stands in both its looks). The one
     *  widget is placed by whichever of its sections is shown. */
    struct Placement {
        int section = -1;
        std::optional<juce::Point<int>> at;
        std::optional<juce::Point<int>> nudge;
    };
    std::vector<Placement> alsoIn;
    bool shown = true; ///< A `show` condition's current result.
    bool collapses =
        false; ///< A code rule that hides it also takes its cell away (the Macros above the Controllers count).
    bool dimmed = false; ///< A `dim` condition or a code dim rule greys it out now.
    bool inBand = false; ///< A face's knob that stands between the port names instead of in its section's rows.
    bool pill = false;   ///< A footer, row, lane or mode-row toggle, drawn as the small pill.
    bool small =
        false; ///< A knob in the Out lane or a small-knob lane: the small dial (caption above, value box below).
    bool underColumns = false; ///< A lane cell placed under its lane's columns (CardParamItem::underColumns).
    /** A Sync button (CardWidget::Sync) in a lane: no cell of its own; it sits at the end of the caption of the control
     *  after it (`syncHosts`: that control's item index in each section that lists the button), or on the lane's title
     *  when it switches several controls (cardbody::laneTitleSyncOf). */
    bool sync = false;
    std::vector<int> syncHosts;
    /** Where the last applied layout put this control in a lane grid (the keyboard reads it): the lane, its column and
     *  the cell's place in that column, plus the grid's own top-left; lane < 0 = not in a lane grid. */
    struct LaneSpot {
        int lane = -1;
        int column = 0;
        int row = 0;
        int gridY = 0;
        int gridX = 0;
        bool feelCell = false; ///< the cell has a length knob, so its Sync button is read before the knob
    };
    mutable LaneSpot laneSpot;
    bool keyField = false; ///< The sequencers' Key: a follow-or-own key field in a wider cell (a Choice otherwise).
    /** The Song key switch of a sound module's pitch (PitchKeySwitch), drawn as a PitchKeyPill. */
    bool pitchKey = false;
    bool open = true; ///< A view only: shown now (the layout's `open`, then the card's toggle).
    /** A view only: how much of its height it takes now while it fades in or out (0 to 1), written by the live card
     *  body each time it lays out; negative = follow `open`, as in a plan that is only measured. */
    mutable float reveal = -1.0f;

    /** The item's editor key (CardItemKey.h); empty for a view. */
    juce::String key() const;
    /** The text the card shows for this parameter: the override, else the parameter's name. */
    juce::String captionText() const;
    /** True when this item stands in a lane as a Sync button, in another control's caption or on the lane's title (no
     * cell of its own). */
    bool isLaneSync(const CardBodyPlan& plan) const;
};

/** What a face parameter resolves to: the processor that owns it, the parameter, and the processor's graph node. A null
 *  processor or parameter means the item is dropped. */
struct FaceParam {
    juce::AudioProcessor* module = nullptr;
    juce::RangedAudioParameter* param = nullptr;
    juce::AudioProcessorGraph::NodeID node;
};
/** Maps a face item's node string (a uuid in a project) and parameter id to what it names. */
using FaceParamResolver = std::function<FaceParam(const juce::String& nodeUuid, const juce::String& paramId)>;

/**
 * What a card body shows and where, built from a module and its resolved layout without creating
 * any component, so the same plan can be measured statically or built and laid out live.
 * docs/layout/module-card-layout.md#rendering.
 */
struct CardBodyPlan {
    struct Section {
        juce::String id; ///< The layout section's id; empty in the automatic layout.
        int columns = CardSection::kDefaultColumns;
        std::vector<int> items;             ///< Indices into `items`, in card order.
        std::optional<juce::String> title;  ///< Drawn as a header row above the items; nullopt = none.
        juce::Component* header = nullptr;  ///< The header row; null until built, and without a title.
        juce::Component* divider = nullptr; ///< A row section's 1 px rule on its left; empty at the start of a line.
        std::optional<CardCondition> visibleWhen;
        bool visible = true;  ///< visibleWhen's current result.
        bool holding = false; ///< Not visible any more but still laid out while its controls fade out.
        bool footer = false;  ///< The footer row (CardSection::kFooterId), always laid out last.
        bool row = false;     ///< A `row` presentation section: laid out beside the row sections around it.
        CardRowFlow flow = CardRowFlow::Packed; ///< How a row section takes the card's width.
        bool lane = false;    ///< A `lane` presentation section: one lane of the lane grid its neighbours form.
        bool outLane = false; ///< The lane grid's Out lane (CardSection::kOutLaneId): small knobs, bottom aligned.
        bool smallKnobs =
            false;         ///< A lane whose knobs are small and stack in the whole band (CardSection::smallKnobs).
        bool mode = false; ///< The mode row (CardSection::kModeRowId) of a card with a lane grid.
        juce::Component* titleRule = nullptr; ///< A titled lane's hairline under its title; null until built.
        /** The Song key switch on this lane's title (an item index, not one of `items`), or -1. It stands with the
         * pitch control wherever a layout puts that. */
        int titlePitchKey = -1;
        bool inBand = false;   ///< Every item stands in a face's band: the section takes no room and has no title.
        bool freeform = false; ///< An item has a free position: the section is placed by position, not in runs.
        int tabGroup = -1;     ///< Index into CardBodyPlan::tabGroups; -1 = a grid section.
        int altGroup = -1;     ///< Index into CardBodyPlan::altGroups; -1 = none.
        /** Where the last applied layout put this section's cells: the y below its header and the y
         *  below its last cell, in card pixels. Written by a live layout pass only (a free position is
         *  relative to cellTop); stale for a tab section, whose controls the on-card editor outlines but never moves.
         */
        mutable int cellTop = 0;
        mutable int cellBottom = 0;

        /** True when the section draws a header row: a non-empty title, over its items or, once the last control
         *  has left, over an empty slot (a group keeps its title). A tab's title is its tab, never a header row. */
        bool hasHeader() const { return tabGroup < 0 && title.has_value() && title->trim().isNotEmpty(); }
        /** A titled group with nothing in it (a grid one, or one of a flowed run): it keeps its title and one row of
         * room to drop a control on. */
        bool isEmptyTitled() const { return hasHeader() && items.empty() && !lane && (!row || flows()) && !footer; }
        /** False for an untitled section with nothing of its own to draw. */
        bool takesRoom() const { return hasHeader() || (!items.empty() && !inBand); }
        /** A row section whose run arranges itself by the card's width (CardBodyFlow.cpp). */
        bool flows() const { return row && flow != CardRowFlow::Packed; }
    };

    /** Consecutive `presentation: tab` sections: one tab strip, one section's items shown at a time. */
    struct TabGroup {
        std::vector<int> sections;        ///< Indices into `sections`, in tab order.
        int selected = 0;                 ///< Index into `sections`: the tab shown now (per card, not saved).
        juce::Component* strip = nullptr; ///< The tab strip; null until built.
    };

    /** Consecutive sections whose `visibleWhen` test one parameter for values no two share (the ADSR's Time and
     *  Tempo looks): they take the same area, the card keeps the tallest one's height, and only the one that
     *  holds is placed. */
    struct AltGroup {
        std::vector<int> sections; ///< Indices into `sections`, in layout order.
    };

    /** Consecutive `show` items testing one parameter: they share one cell, so a swap never resizes. */
    struct SwapGroup {
        std::vector<int> members;                               ///< Item indices, in layout order.
        CardBodyItem::Kind cellKind = CardBodyItem::Kind::Knob; ///< The member kind with the tallest cell.
        int span = 1; ///< The widest member's span (drawn by the mode row only).
    };

    /** A code dim rule bound to this module's items and parameters. */
    struct DimRule {
        int item = -1;
        std::vector<juce::RangedAudioParameter*> watched;
        std::function<bool(juce::AudioProcessor&)> dims;
        bool hides = false;        ///< Hides the item (CardBodyItem::shown) instead of dimming it.
        bool collapses = false;    ///< With `hides`: the hidden item takes no cell either.
        juce::String disabledHint; ///< Not empty: the item is disabled too while the rule applies, with this tooltip.
    };

    /** What a re-evaluation changed: any result at all, and whether a section appeared or went. */
    struct ConditionChange {
        bool any = false;
        bool sections = false;
    };

    std::vector<CardBodyItem> items; ///< Parameter items in declaration order (the build order), then views.
    std::vector<Section> sections;   ///< Placement, top to bottom; footer sections last.
    std::vector<int> more;           ///< Hidden or unplaced parameter items, in declaration order.
    std::vector<SwapGroup> swapGroups;
    std::vector<TabGroup> tabGroups;
    std::vector<AltGroup> altGroups;
    std::vector<DimRule> dimRules;
    /** Built by forFace: items name their own member nodes, so a parameter id alone is not an item's key. */
    bool face = false;

    /** The mode row's y range in card pixels after the last layout (-1 before the first); the keyboard order reads a
     *  pill and a combo of the row as one line. */
    mutable int modeRowTop = -1;
    mutable int modeRowBottom = -1;

    /** `layout` nullopt = the automatic layout; `dimRules` apply only with a layout. Conditions are
     *  evaluated against the module's current values. The module must outlive the plan. */
    static CardBodyPlan forModule(juce::AudioProcessor& module, const std::optional<CardLayout>& layout,
                                  const std::vector<CardDimRule>& dimRules = {});

    /** The plan of a macro's face: `layout`'s param items, each naming a member node that `resolve` maps to the
     *  processor and parameter to bind. An item that cannot be resolved (or names a parameter twice) is dropped; views,
     *  hidden parameters, section conditions and the More row do not apply. The processors must outlive the plan.
     *  `bandKnobs` of its Macros knobs stand between the port names (markFaceBand). */
    static CardBodyPlan forFace(const CardLayout& layout, const FaceParamResolver& resolve, int bandKnobs = 0);

    /** Re-reads every condition and dim rule now. An item reads its own `module`; `module` (null for a face) stands in
     *  for a section's condition and for any item without one. Message thread. */
    ConditionChange evaluateConditions(juce::AudioProcessor* module = nullptr);
    ConditionChange evaluateConditions(juce::AudioProcessor& module) { return evaluateConditions(&module); }
    /** Every parameter a condition or dim rule reads, once each. */
    std::vector<juce::RangedAudioParameter*> watchedParameters(juce::AudioProcessor* module = nullptr) const;
    std::vector<juce::RangedAudioParameter*> watchedParameters(juce::AudioProcessor& module) const {
        return watchedParameters(&module);
    }

    /** The tooltip of the rule that disables `item` right now, or empty when no rule does. */
    juce::String disabledHint(int item, juce::AudioProcessor* module = nullptr) const;
    juce::String disabledHint(int item, juce::AudioProcessor& module) const { return disabledHint(item, &module); }

    /** The parameter item for `paramId` (or a face item key), or -1. */
    int findParam(const juce::String& paramId) const;
    /** The item of a face for `paramId` on the member `faceNode` (the layout's node string), or -1. */
    int findParam(const juce::String& paramId, const juce::String& faceNode) const;
    /** True when the item sits in a section shown now (a swapped-out member keeps its cell); a tab
     *  section is shown only while its tab is selected. */
    bool isOnCard(int item) const;
    /** True when the item sits in a tab section, selected or not. */
    bool isTabbed(int item) const;
    /** True when the item sits in a look of an alternative group: out of view in the other look it still keeps its
     *  cell and its knob-bound CV jack, so the gutter never changes with the look. */
    bool isInAltGroup(int item) const;
    /** The item's free position in `section` (its own, or one it was named again in); nullopt = flows. */
    std::optional<juce::Point<int>> atIn(int item, int section) const;
    /** The item's lane nudge in `section` (its own, or one it was named again in); nullopt = none. */
    std::optional<juce::Point<int>> nudgeIn(int item, int section) const;
    /** The text on a tab section's tab: its title, else its id. */
    juce::String tabTitle(int section) const;
    bool hasFooter() const;
    /** True when some section is a lane of the lane grid. */
    bool hasLanes() const;
    /** True when some section is the mode row of a lane grid (it holds the card's chrome toggles as pills). */
    bool hasModeRow() const;
    /** True for the mode row's selector: its first control, when the layout asked for a switch or a choice (any other
     *  control of the row, an Oversampling choice or a pill, sits at the right end). */
    bool isModeSelector(int item) const;
};

/** True when `condition` holds for `module` now: a choice's value string or a bool's "true"/"false"
 *  is in `is`. A parameter the module lacks, or of another type, never applies its effect (true). */
bool cardConditionHolds(const CardCondition& condition, juce::AudioProcessor& module);

/** True when `item` is the large knob on a note-division choice (NoteLengthKnob). */
bool cardBodyIsSteppingKnob(const CardBodyItem& item);
/** The room a cell keeps under its knob for the S | T | D picker: 0 unless the item, or a member of its swap
 *  group, is a stepping knob (so the free knob's cell has it too and nothing moves on a flip). */
int cardBodyFeelRoom(const CardBodyPlan& plan, int group, int item);

/** The segments a switch for `param` shows, left to right: a choice's values, a bool's off and on
 *  texts; empty for any other parameter. */
juce::StringArray cardBodySegmentLabels(const juce::RangedAudioParameter& param);

/** True for the slider kinds (knob, large knob, faders): a modulation target lands on these. */
bool isContinuousKind(CardBodyItem::Kind kind);

/** The kind `widget` draws `param` as, or the parameter's automatic kind when the widget does not
 *  suit it (a fader on a choice, a segmented switch with too many values); nullopt = no widget. */
std::optional<CardBodyItem::Kind> cardBodyKindFor(const juce::RangedAudioParameter& param, CardWidget widget);

/** True when a Choice parameter may draw as a stepped fader (FaderV, FaderVLong or FaderH) in this place: when its
 *  item sits in a look of an alternative group (`sectionIsLook`, a section with `visibleWhen`) or is a member of a
 *  swap group whose other member is a vertical fader (`swapsWithVerticalFader`). The plan's kind choice and the
 *  editor's widget choices both ask this one rule, so the panel offers Show as, Direction and Fader size exactly
 *  where the card draws a fader. */
bool steppedFaderAllowed(const juce::RangedAudioParameter& param, bool sectionIsLook, bool swapsWithVerticalFader);

/** An XY pad item's height under its caption: a pad on a Macros knob has an axis strip above and below its plot, for
 *  the Uni / Bi chips. */
int xyPadHeight(const CardBodyItem& item);
/** Captions every Macros knob in `plan` with its module's own name for it, and an XY pad with both its axes' names
 *  (nothing on any other module). */
void applyMacroNames(juce::AudioProcessor& module, CardBodyPlan& plan);
/** The same for a plan whose items each name their own processor (a face). */
void applyMacroNames(CardBodyPlan& plan);

/** True when the card builds its parameter widgets through a CardBody (every built-in module). */
bool cardBodyBuildsWidgetsFor(juce::AudioProcessor& module);

/** True when the card's body is laid out from layout data (false for the bespoke cards). */
bool cardBodyLayoutIsDataDriven(juce::AudioProcessor& module);

} // namespace synth
