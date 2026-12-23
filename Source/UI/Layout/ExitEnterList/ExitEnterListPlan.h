#pragma once

#include "UI/Layout/ExitEnterTimeline.h"
#include <cstdint>
#include <juce_graphics/juce_graphics.h>
#include <map>
#include <optional>
#include <set>
#include <vector>

// ExitEnterListPlan.h (docs/layout/animation.md "Delete and undo animation"): the pure half of the row/column motion
// of a list that loses or regains an item (the timeline's track rows, the mixer's strip columns). A picture of the list
// is cut into slices along one axis, one per item, and the plan says where each slice is drawn at every moment of
// the ExitEnterTimeline. No components and no clock, so it is unit-tested headlessly.
//
//   delete : the picture is of the list BEFORE (it holds the item). The item's slice shrinks in place (exit); the
//            slices after it then slide to where the model put them (gap).
//   undo   : the picture is of the list AFTER (it holds the item again). The slices after the item start where they
//            would be without it and slide to their places (gap), then the item's slice grows (grow) and a 1 px accent
//            outline fades (outline).
namespace synth::ui {

enum class ListAxis { Vertical, Horizontal };

/** One item of a list, along the axis: where it starts and how long it is (both in the picture's coordinates). */
struct ExitEnterListRow {
    juce::String key;
    float start = 0.0f;
    float extent = 0.0f;
};

struct ExitEnterListItem {
    enum class Role { Stay, Exit, Enter };

    juce::String key; // empty for the tail: whatever the picture shows past the last item
    Role role = Role::Stay;
    float srcStart = 0.0f; // the slice of the picture
    float extent = 0.0f;
    float fromStart = 0.0f; // Stay: the gap phase slides the slice from here ...
    float toStart = 0.0f;   // ... to here. An Exit or Enter slice sits at srcStart unless `withSpace`.
    // An Enter or Exit slice that grows or shrinks with the space it takes: fromStart..toStart is its leading edge.
    bool withSpace = false;
    // An Enter or Exit slice that travels: its original's start (where it begins, or where it ends), in the picture.
    bool travels = false;
    float originStart = 0.0f;

    bool isTail() const noexcept { return key.isEmpty(); }
};

struct ExitEnterListPlan {
    using Row = ExitEnterListRow;
    using Item = ExitEnterListItem;

    /** `before` holds the removed items; the picture (`pictureExtent` long) is of that state. */
    static std::vector<Item> forRemoval(const std::vector<Row>& before, const std::vector<Row>& after,
                                        float pictureExtent);
    /** `after` holds the `added` items; the picture is of that state. The others start where they stood without them.
     */
    static std::vector<Item> forInsertion(const std::vector<Row>& after, const std::vector<juce::String>& added,
                                          float pictureExtent);

    /** Item key -> key of the item it was copied from. */
    using SourceOf = std::map<juce::String, juce::String>;
    /** forInsertion where each added item comes out of its source: false (and `items` untouched) unless every added
     *  item has a source among `after`, so the caller falls back to the plain grow-in. */
    static bool forInsertionFromSource(const std::vector<Row>& after, const std::vector<juce::String>& added,
                                       const SourceOf& sourceOf, float pictureExtent, std::vector<Item>& items);
    /** forRemoval where each removed item goes back into its source: false (and `items` untouched) unless every removed
     *  item has a source among `after`. */
    static bool forRemovalIntoSource(const std::vector<Row>& before, const std::vector<Row>& after,
                                     const SourceOf& sourceOf, float pictureExtent, std::vector<Item>& items);

    /** Makes every added or removed slice grow or shrink in step with the space it takes, as one movement. All or
     *  nothing: false (and `items` untouched) unless every such slice's key is in `keys`. */
    static bool moveWithSpace(std::vector<Item>& items, const std::set<juce::String>& keys);

    /** Which phases the items need: exit if one leaves, enter if one comes back, gap if a slice slides. */
    static ExitEnterTimeline timelineFor(const std::vector<Item>& items);

    /** Where and how a slice is drawn. `start` is along the axis; the slice is `extent` long there, scaled about its
     *  centre by `scale` and drawn at `alpha`; `outlineAlpha` > 0 draws the 1 px accent outline around its slot. */
    struct Drawn {
        float start = 0.0f;
        float extent = 0.0f;
        float scale = 1.0f;
        float alpha = 1.0f;
        float outlineAlpha = 0.0f;
        float lift = 0.0f; // > 0: drawn lifted (shadow, raised fill, accent edge), 1 while it leaves its original
    };
    /** Empty when the slice is not drawn at this moment (an exited item, an item not yet grown). */
    static std::optional<Drawn> drawnAt(const Item& item, const ExitEnterTimeline::Frame& frame, bool reducedMotion);
};

/** What a list panel remembers about how an item arrived, so the undo and redo of that arrival play the same
 *  movement. A user's delete forgets the item; a project load forgets everything. */
struct ExitEnterListMemory {
    ExitEnterListPlan::SourceOf origins; // copy key -> the key it was copied from
    std::set<juce::String> newKeys;      // added by the user: each grows and shrinks with its space

    /** Forgets everything when the document's replace count has moved on: old keys mean nothing to a new project. */
    void forgetIfReplaced(std::int64_t replaceCount) {
        if (replaceCountSeen_ == replaceCount)
            return;
        replaceCountSeen_ = replaceCount;
        origins.clear();
        newKeys.clear();
    }

    void forget(const juce::String& key) {
        origins.erase(key);
        newKeys.erase(key);
    }

private:
    std::int64_t replaceCountSeen_ = -1;
};

/** Which rows of one list the user added, worked out from what the list holds, for a list that is not told about its
 *  adds and removes. newKeys() is what ExitEnterListPlan::moveWithSpace takes. */
class ExitEnterListArrivals {
public:
    /** The keys the list holds now; true when they differ from the last call. A user's change marks what came in (when
     *  nothing left) and forgets what left; an undo or redo (`restored`) does neither. */
    bool observe(const std::vector<juce::String>& keys, bool restored);
    const std::set<juce::String>& newKeys() const noexcept { return newKeys_; }

private:
    std::set<juce::String> known_, newKeys_;
};

} // namespace synth::ui
