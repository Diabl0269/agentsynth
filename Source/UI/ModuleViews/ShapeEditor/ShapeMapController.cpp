// ShapeMapController.cpp -- map gestures as undoable shape-list edits.
#include "ShapeMapController.h"
#include "Modules/Shapes/MorphNoteDots.h"
#include "Modules/Shapes/MorphShapes.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kDuplicateOffset = 0.07f;
constexpr int kNameLimit = 64;
/** The share of the blend a shape has when the cursor is on its dot; a close neighbour keeps a few percent. */
constexpr float kSitsOnWeight = 0.95f;
// Top left, top right, bottom left, bottom right: the order the first four shapes take.
constexpr float kCorners[][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}};
constexpr int kNumCorners = 4;

float clamp01(float v) { return juce::jlimit(0.0f, 1.0f, v); }

/** Moving a dot on the map keeps any depth it has: the list only grows. */
void setPosition(ShapeItem& shape, float x, float y) {
    if (shape.position.size() < 2)
        shape.position.resize(2, 0.5f);
    shape.position[0] = clamp01(x);
    shape.position[1] = clamp01(y);
}

/** Sets the dot's place on hidden axis `axis` (0 is depth); the list only grows. */
void setHiddenOf(ShapeItem& shape, int axis, float value) {
    const auto at = (size_t)(2 + axis);
    if (shape.position.size() <= at)
        shape.position.resize(at + 1, 0.5f);
    shape.position[at] = clamp01(value);
}

float positionOf(const ShapeItem& shape, int axis) {
    return (int)shape.position.size() > axis ? shape.position[(size_t)axis] : 0.5f;
}

// A shape's colour belongs to the shape, not to its place in the list: before the list changes, every shape that
// still wears its index's colour is given that slot for good, and a shape that arrives takes the lowest free slot.
void keepColourSlots(std::vector<ShapeItem>& shapes) { synth::morph::assignColourSlots(shapes); }

void insertWithFreshSlot(std::vector<ShapeItem>& shapes, int index, ShapeItem shape) {
    keepColourSlots(shapes);
    shape.colourIndex = -1;
    shapes.insert(shapes.begin() + index, std::move(shape));
    keepColourSlots(shapes);
}
} // namespace

/** Dot drags are one bracket each (begin on the first movement, end on release), the cursor is the adapter's own
    gesture, and every discrete action below brackets itself. */
ShapeMapController::ShapeMapController(MorphMap& map, ShapeListAdapter& adapter)
    : map_(map)
    , adapter_(adapter)
    , shapesWatch_(adapter.restoreSerial())
    , cursorWatch_(adapter.restoreSerial())
    , followPump_(map) {
    followPump_.onFrame = [this] { return followFrame(); };
    map_.onGestureStart = [this](MorphMap::Gesture g) {
        if (g == MorphMap::Gesture::Cursor)
            adapter_.beginCursorGesture();
        else if (g == MorphMap::Gesture::Depth)
            adapter_.beginDepthGesture(map_.getGestureAxis());
        else {
            adapter_.beginEdit();
            dotEditOpen_ = true;
        }
    };
    map_.onGestureEnd = [this](MorphMap::Gesture g) {
        if (g == MorphMap::Gesture::Cursor)
            adapter_.endCursorGesture();
        else if (g == MorphMap::Gesture::Depth)
            adapter_.endDepthGesture();
        else {
            adapter_.endEdit();
            dotEditOpen_ = false;
        }
    };
    map_.onCursorMoved = [this](float x, float y) {
        staleReading_.reset();
        adapter_.setCursor({x, y});
    };
    map_.onDotMoved = [this](int index, float x, float y) {
        auto shapes = adapter_.getShapes();
        if (index < 0 || index >= (int)shapes.size())
            return;
        setPosition(shapes[(size_t)index], x, y);
        adapter_.setShapes(shapes);
        refreshedGeneration_ = adapter_.getGeneration(); // the map moved the dot itself
        if (onChanged)
            onChanged();
    };
    map_.onDepthMoved = [this](float z) { adapter_.setCursorDepth(z); };
    const auto moveHidden = [this](int index, int axis, float value) {
        auto shapes = adapter_.getShapes();
        if (index < 0 || index >= (int)shapes.size())
            return;
        setHiddenOf(shapes[(size_t)index], axis, value);
        adapter_.setShapes(shapes);
        refreshedGeneration_ = adapter_.getGeneration();
        if (onChanged)
            onChanged();
    };
    map_.onDotDepthMoved = [moveHidden](int index, float z) { moveHidden(index, 0, z); };
    map_.onDotExtraMoved = moveHidden;
    map_.onExtraMoved = [this](int axis, float value) { adapter_.setCursorDepth(value, axis); };
    map_.onAddAt = [this](float x, float y) { addShapeAt(x, y); };
    map_.onSelect = [this](int index) {
        if (onSelect)
            onSelect(index);
    };
    map_.onEditDot = [this](int index) {
        if (onEdit)
            onEdit(index);
    };
    map_.onDuplicateDot = [this](int index) { duplicateShape(index); };
    map_.onDeleteDot = [this](int index) { deleteShape(index); };
    map_.onInsertAfterDot = [this](int index) { return insertShapeAfter(index); };
    map_.onRenameDot = [this](int index, const juce::String& name) { renameShape(index, name); };
    map_.onPreviewDotColour = [this](int index, juce::Colour colour) {
        auto shapes = adapter_.getShapes();
        if (index < 0 || index >= (int)shapes.size())
            return;
        shapes[(size_t)index].colour = colour.getARGB();
        adapter_.setShapes(shapes);
        changed();
    };
    map_.onCommitDotColour = [this](int index, std::optional<juce::uint32> original,
                                    std::optional<juce::uint32> chosen) { commitDotColour(index, original, chosen); };
    if (auto* props = adapter_.getApplicationProperties())
        map_.colourFavourites = props->getUserSettings();
    map_.canDeleteDot = [this] { return adapter_.canBeEmpty() || (int)adapter_.getShapes().size() > 1; };
}

/** True while a restore runs or one finished since `seenSerial` was taken; takes the serial. */
bool ShapeMapController::restoreSince(RestoreWatch& watch) const {
    return watch.take(adapter_.isRestoring(), adapter_.restoreSerial());
}

void ShapeMapController::refresh() {
    pushDots(restoreSince(shapesWatch_));
    syncCursor();
}

void ShapeMapController::pushDots(bool glide, bool keepSelection) {
    refreshedGeneration_ = adapter_.getGeneration(); // first: setDots may call back into a listener that asks again
    std::vector<MorphMap::Dot> dots;
    for (const auto& shape : adapter_.getShapes())
        dots.push_back({shape.name,
                        positionOf(shape, 0),
                        positionOf(shape, 1),
                        shape.colour,
                        shape.colourIndex,
                        positionOf(shape, 2),
                        {positionOf(shape, 3), positionOf(shape, 4), positionOf(shape, 5)}});
    map_.set3D(adapter_.is3D());
    syncDirections((int)dots.size());
    map_.setDots(std::move(dots), glide, keepSelection);
    map_.setCursorVisible(adapter_.hasCursor());
}

void ShapeMapController::refreshIfStale() {
    if (refreshedGeneration_ != adapter_.getGeneration())
        refresh();
}

int ShapeMapController::shownShape() const {
    const int count = (int)map_.getDots().size();
    if (count <= 1)
        return count - 1;
    const int selected = map_.getSelected();
    if (!adapter_.hasCursor())
        return juce::jlimit(0, count - 1, selected);
    return !map_.isCursorSelected() && selected >= 0 && selected < count ? selected : -1;
}

bool ShapeMapController::ringSitsOn(int index) const {
    const auto& dots = map_.getDots();
    const int count = juce::jmin((int)dots.size(), synth::morph::kMaxShapes);
    if (index < 0 || index >= count || !adapter_.hasCursor())
        return false;
    using Row = std::array<float, synth::morph::kMaxShapes>;
    Row xs{}, ys{}, zs{}, weights{};
    std::array<Row, synth::morph::kExtraDirections> extras{};
    synth::morph::ShapeAxes axes{xs.data(), ys.data(), zs.data(), {}};
    for (size_t k = 0; k < extras.size(); ++k)
        axes.extra[k] = extras[k].data();
    for (size_t i = 0; i < (size_t)count; ++i) {
        xs[i] = dots[i].x;
        ys[i] = dots[i].y;
        zs[i] = dots[i].z;
        for (size_t k = 0; k < extras.size(); ++k)
            extras[k][i] = dots[i].extra[k];
    }
    const auto cursor = getBlendCursor();
    synth::morph::blendWeightsAt(axes, count, cursor.at.x, cursor.at.y, cursor.depth, cursor.extra, weights.data());
    return weights[(size_t)index] >= kSitsOnWeight;
}

namespace {
bool cursorDiffers(juce::Point<float> a, juce::Point<float> b) {
    return std::abs(a.x - b.x) > 1.0e-4f || std::abs(a.y - b.y) > 1.0e-4f;
}
} // namespace

bool ShapeMapController::isStale(juce::Point<float> reading, bool restored) {
    if (staleReading_.has_value() && (restored || cursorDiffers(*staleReading_, reading)))
        staleReading_.reset();
    return staleReading_.has_value();
}

juce::Point<float> ShapeMapController::getHeardCursor() const {
    const auto reading = adapter_.getCursor();
    return staleReading_.has_value() && !cursorDiffers(*staleReading_, reading) ? map_.getCursor() : reading;
}

ShapeCursor ShapeMapController::getBlendCursor() const {
    auto cursor = adapter_.readCursor();
    cursor.at = getHeardCursor();
    return cursor;
}

bool ShapeMapController::syncCursor() {
    if (!adapter_.hasCursor())
        return false;
    const auto cursor = adapter_.getCursor();
    const bool restored = restoreSince(cursorWatch_);
    const bool depth = syncDepth(restored);
    if (isStale(cursor, restored) || !cursorDiffers(map_.getCursor(), cursor))
        return depth;
    map_.setCursor(cursor.x, cursor.y, restored);
    return true;
}

/** The 3D switch (undo, a preset or the card's pill can flip it) and the ring's depth; true when either moved. */
bool ShapeMapController::syncDepth(bool glide) {
    const bool on = adapter_.is3D();
    bool moved = on != map_.is3D();
    map_.set3D(on);
    moved |= syncDirections((int)map_.getDots().size());
    for (int axis = 0; on && axis <= synth::morph::kExtraDirections; ++axis) {
        if (axis > 0 && (map_.getShownDirections() & (1u << (axis - 1))) == 0)
            continue;
        const float depth = adapter_.getCursorDepth(axis);
        if (std::abs(map_.getDepth(axis) - depth) > 1.0e-4f) {
            map_.setDepth(depth, glide, axis);
            moved = true;
        }
    }
    return moved;
}

/** Which of Morph 4..6 the map shows and which of those count; true when either changed. */
bool ShapeMapController::syncDirections(int shapeCount) {
    const unsigned on = adapter_.directionsOn();
    const unsigned active = synth::morph::effectiveMask(on, shapeCount);
    if (on == map_.getShownDirections() && active == map_.getActiveDirections())
        return false;
    map_.setDirections(on, active);
    return true;
}

// The tick only notices the motion; while the frames run they do the following, and the tick leaves the cursor to
// them. Reading the modulated cursor per display frame is smooth because automation and CV land per audio block.
void ShapeMapController::pollCursor() {
    adapter_.pollHeldNotes();
    if (followPump_.isRunning())
        return;
    const bool cursorMoved = syncCursor();
    if (syncNotes() || cursorMoved)
        followPump_.start();
}

bool ShapeMapController::syncNotes() {
    return map_.syncNotes(adapter_.noteDots(), juce::Time::getMillisecondCounterHiRes());
}

// An undo or redo still glides (setCursor with the restore flag); every other step moves the cursor at once and
// leaves its spoken names to the first frame it rests on.
bool ShapeMapController::followFrame() {
    bool moved = false;
    if (adapter_.hasCursor()) {
        const auto cursor = adapter_.getCursor();
        const bool restored = restoreSince(cursorWatch_);
        moved = syncDepth(restored);
        if (!isStale(cursor, restored) && cursorDiffers(map_.getCursor(), cursor)) {
            if (restored)
                map_.setCursor(cursor.x, cursor.y, true);
            else
                map_.followCursor(cursor.x, cursor.y);
            moved = true;
        }
    }
    if (onFollowFrame)
        onFollowFrame();
    if (!moved)
        map_.flushCursorNames();
    return syncNotes() || moved; // after the cursor: the notes keep clear of the ring where it is now
}

void ShapeMapController::changed() {
    refresh();
    if (onChanged)
        onChanged();
}

/** "Shape N", counting up past any name already taken, so two shapes never share a name (a screen reader would
    read them out identically). */
juce::String ShapeMapController::uniqueName(const std::vector<ShapeItem>& shapes, const juce::String& wanted) const {
    auto taken = [&](const juce::String& name) {
        for (const auto& s : shapes)
            if (s.name == name)
                return true;
        return false;
    };
    const juce::String base = wanted.substring(0, kNameLimit - 4);
    juce::String name = base;
    for (int n = 2; taken(name); ++n)
        name = base + " " + juce::String(n);
    return name;
}

int ShapeMapController::addShapeAt(float x, float y) { return addShapeAtIndex(x, y, (int)adapter_.getShapes().size()); }

int ShapeMapController::addShapeAt(float x, float y, const std::function<void(ShapeItem&)>& customise) {
    return addShapeAtIndex(x, y, (int)adapter_.getShapes().size(), customise);
}

/** The shape lands at `listIndex` in the list (the end for a click), selected: one undo step, or part of the dot
    gesture the map has open (a press that adds a dot and drags it). */
int ShapeMapController::addShapeAtIndex(float x, float y, int listIndex,
                                        const std::function<void(ShapeItem&)>& customise) {
    auto shapes = adapter_.getShapes();
    if ((int)shapes.size() >= adapter_.getMaxShapes())
        return -1;
    if (!dotEditOpen_)
        adapter_.beginEdit();
    ShapeItem shape = adapter_.makeShapeAt(clamp01(x), clamp01(y));
    shape.name =
        uniqueName(shapes, shape.name.isEmpty() ? "Shape " + juce::String((int)shapes.size() + 1) : shape.name);
    setPosition(shape, x, y);
    placeOnDirections(shape);
    if (customise)
        customise(shape); // a halfway shape's own place wins over the ring's
    const int index = juce::jlimit(0, (int)shapes.size(), listIndex);
    insertWithFreshSlot(shapes, index, std::move(shape));
    adapter_.setShapes(shapes);
    if (!dotEditOpen_)
        adapter_.endEdit();
    refresh();
    map_.setSelected(index); // before onChanged: a listener reads the list and the selection together
    if (onChanged)
        onChanged();
    if (onSelect)
        onSelect(index);
    return index;
}

void ShapeMapController::placeOnDirections(ShapeItem& shape) const {
    for (int i = 0; i < synth::morph::kExtraDirections; ++i)
        if ((adapter_.directionsOn() & (1u << i)) != 0)
            setHiddenOf(shape, i + 1, adapter_.getCursorDepth(i + 1));
}

/** The candidate on a 5 x 5 grid furthest from every existing dot, so the Add button never stacks a shape on one. */
int ShapeMapController::addShapeInFreeSpot() {
    const auto shapes = adapter_.getShapes();
    float bestX = 0.5f, bestY = 0.5f, bestDistance = -1.0f;
    for (int gy = 0; gy < 5; ++gy)
        for (int gx = 0; gx < 5; ++gx) {
            const float x = 0.1f + 0.2f * (float)gx;
            const float y = 0.1f + 0.2f * (float)gy;
            float nearest = 10.0f;
            for (const auto& s : shapes)
                nearest = juce::jmin(nearest, std::hypot(x - positionOf(s, 0), y - positionOf(s, 1)));
            if (nearest > bestDistance) {
                bestDistance = nearest;
                bestX = x;
                bestY = y;
            }
        }
    return addShapeAt(bestX, bestY);
}

int ShapeMapController::duplicateShape(int index) {
    auto shapes = adapter_.getShapes();
    if (index < 0 || index >= (int)shapes.size() || (int)shapes.size() >= adapter_.getMaxShapes())
        return -1;
    adapter_.beginEdit();
    ShapeItem copy = shapes[(size_t)index];
    copy.name = uniqueName(shapes, copy.name + " copy");
    setPosition(copy, positionOf(copy, 0) + kDuplicateOffset, positionOf(copy, 1) + kDuplicateOffset);
    insertWithFreshSlot(shapes, index + 1, std::move(copy));
    adapter_.setShapes(shapes);
    adapter_.endEdit();
    refresh();
    map_.setSelected(index + 1);
    if (onChanged)
        onChanged();
    if (onSelect)
        onSelect(index + 1);
    return index + 1;
}

/** Halfway to the next shape; the last shape has no next one, so the new one goes where the Add button puts it. */
int ShapeMapController::insertShapeAfter(int index) {
    const auto shapes = adapter_.getShapes();
    if (index < 0 || index >= (int)shapes.size())
        return -1;
    if (index + 1 == (int)shapes.size())
        return addShapeInFreeSpot();
    const auto& from = shapes[(size_t)index];
    const auto& to = shapes[(size_t)index + 1];
    std::function<void(ShapeItem&)> halfwayDepth;
    const auto size = juce::jmax(from.position.size(), to.position.size());
    if (size > 2)
        halfwayDepth = [from, to, size](ShapeItem& s) {
            for (int i = 2; i < (int)size; ++i)
                setHiddenOf(s, i - 2, (positionOf(from, i) + positionOf(to, i)) * 0.5f);
        };
    return addShapeAtIndex((positionOf(from, 0) + positionOf(to, 0)) * 0.5f,
                           (positionOf(from, 1) + positionOf(to, 1)) * 0.5f, index + 1, halfwayDepth);
}

/** Only x and y move: every dot keeps the rest of its position, and the cursor its depth. The cursor gesture
    brackets the whole graph, so the shapes and the Morph X / Y knobs undo together. The map is told to glide before the
   owner hears of the change: a second push of the same dots leaves the glide running. */
void ShapeMapController::fourCorners() {
    auto shapes = adapter_.getShapes();
    keepColourSlots(shapes);
    const auto readingBefore = adapter_.getCursor();
    for (const auto& fill : adapter_.getCornerFills()) {
        if ((int)shapes.size() >= juce::jmin(kNumCorners, adapter_.getMaxShapes()))
            break;
        const bool used = std::any_of(shapes.begin(), shapes.end(),
                                      [&fill](const ShapeItem& shape) { return shape.curve == fill.curve; });
        if (used)
            continue;
        ShapeItem item;
        item.curve = fill.curve;
        item.name = uniqueName(shapes, fill.name);
        // Placed as an added shape is: with 3D on it takes the cursor's depth, with 3D off it stores none.
        item.position = adapter_.makeShapeAt(0.5f, 0.5f).position;
        placeOnDirections(item);
        insertWithFreshSlot(shapes, (int)shapes.size(), std::move(item));
    }
    for (int i = 0; i < juce::jmin(kNumCorners, (int)shapes.size()); ++i)
        setPosition(shapes[(size_t)i], kCorners[i][0], kCorners[i][1]);

    adapter_.applyAsRestore([this, &shapes] {
        adapter_.beginCursorGesture();
        adapter_.setShapes(shapes);
        adapter_.setCursor({0.5f, 0.5f});
        adapter_.endCursorGesture();
    });
    // This step is our own: taken now, so syncCursor does not treat the old reading as one an undo restored.
    restoreSince(cursorWatch_);
    // The modulated reading is a block behind the knobs: until it changes, it must not pull the ring back.
    staleReading_ = readingBefore;

    pushDots(true, true);
    if (adapter_.hasCursor())
        map_.setCursor(0.5f, 0.5f, true);
    if (onChanged)
        onChanged();
}

/** At least one shape stays unless the adapter's list may be empty. The map settles the selection from the new list
    (the cursor when the selected shape went), so no neighbour is chosen for the user; a list with no cursor stands on
    the neighbour. */
bool ShapeMapController::deleteShape(int index) {
    auto shapes = adapter_.getShapes();
    if (index < 0 || index >= (int)shapes.size() || (shapes.size() <= 1 && !adapter_.canBeEmpty()))
        return false;
    adapter_.beginEdit();
    keepColourSlots(shapes);
    shapes.erase(shapes.begin() + index);
    adapter_.setShapes(shapes);
    adapter_.endEdit();
    changed();
    if (!adapter_.hasCursor() && !shapes.empty()) {
        const int next = juce::jmin(index, (int)shapes.size() - 1);
        map_.setSelected(next);
        if (onSelect)
            onSelect(next);
    }
    return true;
}

/** The preview has been writing the colour live without a step: put the original back unrecorded, then make the one
    recorded edit, so undo returns to the original and a pick that ended where it began records nothing. */
void ShapeMapController::commitDotColour(int index, std::optional<juce::uint32> original,
                                         std::optional<juce::uint32> chosen) {
    auto shapes = adapter_.getShapes();
    if (index < 0 || index >= (int)shapes.size())
        return;
    shapes[(size_t)index].colour = original;
    adapter_.setShapes(shapes);
    if (chosen.has_value()) {
        adapter_.beginEdit();
        shapes[(size_t)index].colour = chosen;
        adapter_.setShapes(shapes);
        adapter_.endEdit();
    }
    changed();
}

void ShapeMapController::renameShape(int index, const juce::String& name) {
    auto shapes = adapter_.getShapes();
    if (index < 0 || index >= (int)shapes.size() || name.trim().isEmpty())
        return;
    adapter_.beginEdit();
    shapes[(size_t)index].name = name.trim().substring(0, kNameLimit);
    adapter_.setShapes(shapes);
    adapter_.endEdit();
    changed();
}

} // namespace synth::ui
