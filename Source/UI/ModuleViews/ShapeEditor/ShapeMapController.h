#pragma once

// ShapeMapController.h -- wires one MorphMap to a ShapeListAdapter: every map gesture becomes an adapter edit with
// its undo bracket, and the map is refreshed from the adapter. The card's map and the editor window's map both use
// it, so they behave identically.
#include "ShapeListAdapter.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include <functional>
#include <optional>

namespace synth::ui {

class ShapeMapController {
public:
    /** Takes over the map's callbacks. Both references must outlive the controller. */
    ShapeMapController(MorphMap& map, ShapeListAdapter& adapter);

    /** Open the shape editor on this shape (double-click, Return, the menu's Edit). */
    std::function<void(int)> onEdit;
    /** The user picked a shape on the map. */
    std::function<void(int)> onSelect;
    /** The list changed through this controller; the owner re-reads whatever else shows it. */
    std::function<void()> onChanged;

    /** Pushes the adapter's shapes and cursor into the map; what an undo or redo moved glides. */
    void refresh();
    /** refresh() when the list changed since the last one, whoever changed it. */
    void refreshIfStale();
    /** What the curve beside this map shows, the one rule every shape view follows: the selected dot's shape wherever
     *  the cursor is, the only shape of a list of one, or -1 for the blend (read only) while the cursor is the
     *  selection. A list with no cursor has no blend and shows its selected shape. */
    int shownShape() const;
    /** The cursor is on shape `index`, so close that what plays is that shape. */
    bool ringSitsOn(int index) const;
    /** The menu item's text. */
    static constexpr const char* kFourCornersText = "Four corners";
    /** Pushes only the cursor (a glide after an undo or redo, otherwise at once); true when it moved. */
    bool syncCursor();
    /** The owner's gated tick: pushes the cursor and, once it moves, follows it on display-rate frames until it rests
     *  (so a modulated cursor glides instead of stepping at the tick's rate). */
    void pollCursor();
    /** Runs on each of those frames after the cursor, for whatever else follows it (the card's curve view). */
    std::function<void()> onFollowFrame;
    MotionFramePump& getFollowPump() noexcept { return followPump_; }

    /** Each is one undo step. Add and duplicate return the new index, or -1 at the shape cap. The new shape takes a
     *  free colour slot; every other shape keeps its own. */
    int addShapeAt(float x, float y);
    /** addShapeAt whose new shape `customise` adjusts (its curve, its name) before it is added, in the same step. */
    int addShapeAt(float x, float y, const std::function<void(ShapeItem&)>& customise);
    int addShapeInFreeSpot();
    int duplicateShape(int index);
    /** A new shape halfway between shape `index` and the next one, listed after `index`; after the last shape, one in
     *  a free spot (addShapeInFreeSpot). -1 at the shape cap. */
    int insertShapeAfter(int index);
    bool deleteShape(int index);
    void renameShape(int index, const juce::String& name);
    /** Puts the first four shapes in the map's corners (adding built-in ones for the empty corners) and the cursor in
     *  the middle, all gliding there. What is selected stays selected. One undo step. */
    void fourCorners();
    /** The cursor as the module hears it; while that reading is still the one from before fourCorners(), where the
     *  ring was put. */
    juce::Point<float> getHeardCursor() const;
    /** getHeardCursor() with the depth and the extra directions: the one cursor every shown blend is computed at. */
    ShapeCursor getBlendCursor() const;

private:
    void pushDots(bool glide, bool keepSelection = false);
    bool isStale(juce::Point<float> reading, bool restored);
    std::optional<juce::Point<float>> staleReading_;
    int addShapeAtIndex(float x, float y, int listIndex, const std::function<void(ShapeItem&)>& customise = {});
    juce::String uniqueName(const std::vector<ShapeItem>& shapes, const juce::String& wanted) const;
    void changed();
    void commitDotColour(int index, std::optional<juce::uint32> original, std::optional<juce::uint32> chosen);

    bool syncDepth(bool glide);
    bool syncDirections(int shapeCount);
    void placeOnDirections(ShapeItem& shape) const;
    bool restoreSince(RestoreWatch& watch) const;
    bool followFrame();
    /** The sounding notes' dots; true while they move. */
    bool syncNotes();

    MorphMap& map_;
    ShapeListAdapter& adapter_;
    std::optional<int> refreshedGeneration_;
    RestoreWatch shapesWatch_;
    RestoreWatch cursorWatch_;
    MotionFramePump followPump_;
    bool dotEditOpen_ = false; // the map holds a dot gesture, which brackets every edit made inside it
};

} // namespace synth::ui
