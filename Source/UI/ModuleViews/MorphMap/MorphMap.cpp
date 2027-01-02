// MorphMap.cpp -- the morph map's content, geometry, pointer handling and dot motion. Painting is MorphMapPaint.cpp;
// the keyboard stops, menu, rename and screen-reader names are MorphMapKeyboard.cpp.
#include "MorphMap.h"
#include "MorphMapInternal.h"
#include "MorphMapNotes.h"
#include "MorphMapPalette.h"
#include "MorphPlot.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/ControlMotion.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/KeyGlide/ColourPick.h"
#include "UI/Layout/KeyGlide/KeyedColourTween.h"
#include "UI/Layout/PointEditing/DoubleClickPress.h"
#include "UI/Layout/PointEditing/PointStack.h"
#include "UI/Layout/PointerChip/PointerChip.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/ReorderDrag/ReorderFramePump.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

static_assert(MorphMap::kDotInset >= 11.0f &&
                  MorphMap::kDotInset >= MorphMap::kDotRadius + MorphMap::kDotRingGap + 1.0f,
              "a dot's selected ring and its keyboard stop's ring must fit inside the plot's border");

namespace {
constexpr float kHitRadius = 10.0f;
constexpr float kBarGap = 2.0f;
constexpr float kDotGap = 2.0f;
constexpr float kEdgeMargin = 1.0f;
constexpr float kMapMin = 0.0f;
constexpr float kMapMax = 1.0f;
} // namespace

MorphMap::MorphMap()
    : colourTween_(std::make_unique<KeyedColourTween>(*this))
    , notes_(std::make_unique<MorphMapNotes>()) {
    setTitle("Morph map");
    setComponentID("morphMap"); // test mode zooms a screenshot of the map
    setDescription("Shapes placed on a map; the cursor blends the shapes around it");
    addReadoutStateProbe();
    setWantsKeyboardFocus(true);
    glideHost_ = makeDefaultGlideHost();
    doubleClick_ = std::make_unique<DoubleClickPress>();
    cursorStop_ = std::make_unique<Stop>(*this, -1);
    addAndMakeVisible(*cursorStop_);
    cursorStop_->setExplicitFocusOrder(1000);
    for (int a = 0; a < 6; ++a) {
        stripStops_[a] = std::make_unique<Stop>(*this, -2 - a);
        stripStops_[a]->setExplicitFocusOrder(1001 + a);
        addAndMakeVisible(*stripStops_[a]);
    }
    for (int a = 2; a < 6; ++a)
        stripStops_[a]->setVisible(false);
    refreshStopNames();
    // An undo or redo glide moves the drawn dots: their keyboard stops (and focus rings) ride with them every frame.
    moveTween_.onDirty = [this](juce::Rectangle<int>) {
        layoutStops();
        repaint();
    };
    depthTween_.onDirty = [this](juce::Rectangle<int>) { repaint(); };
}

MorphMap::~MorphMap() {
    endWheelGesture();
    hideReadout(); // gives back the count it holds on the app's hover tips
    if (glidePump_ != nullptr)
        glidePump_->stop();
}

/** From the plot's edge to the far side of the menu point past the modulation bar: the slider with its gap, the bar,
    and a dot's room with its own gap, so the map's size (and the card's) stays what it was when cables landed there. */
float MorphMap::stripReach() const {
    static_assert(kStripReach == kStripGap + (float)kStripThickness + kBarGap + kModBarThickness + kDotGap +
                                     kStripMenuRoom + kEdgeMargin,
                  "the header's strip reach is this sum");
    static_assert((float)kDepthInset == kStripReach - kPlotMargin, "3D adds the slider's room to the right margin");
    return kStripReach;
}

/** The plot is the bordered square the focus ring frames. The left and the bottom keep room for the sliders, their
    modulation bars and menu points (`stripReach`); the top and the right take only `kPlotMargin`, enough for the ring.
    In 3D the right margin grows to `stripReach` too, for the Morph Z slider, so a map `kDepthInset` px shorter than it
    is wide keeps an exactly square plot. */
juce::Rectangle<float> MorphMap::getPlotArea() const {
    return getLocalBounds()
        .toFloat()
        .withTrimmedLeft(stripReach())
        .withTrimmedRight(kPlotMargin + (float)kDepthInset * reveal_ + extraSpan())
        .withTrimmedTop(kPlotMargin + (float)kCaptionHeight * reveal_)
        .withTrimmedBottom(stripReach());
}

/** Where a dot or the cursor can go: the plot less `kDotInset`, so a dot, its selected ring and the cursor at 0 or 1
    lie wholly inside the border. The sliders and the grid span the same rectangle, so a thumb sits level with its dot.
 */
juce::Rectangle<float> MorphMap::getTravelArea() const { return getPlotArea().reduced(kDotInset); }

juce::Point<float> MorphMap::toPixels(float x, float y) const { return morphplot::toPixels(getTravelArea(), {x, y}); }

juce::Point<float> MorphMap::toMap(juce::Point<float> pixels) const {
    return morphplot::toUnit(getTravelArea(), pixels);
}

juce::Point<float> MorphMap::getDotCentre(int index) const {
    if (index < 0 || index >= (int)dots_.size())
        return {};
    return toPixels(dots_[(size_t)index].x, dots_[(size_t)index].y);
}

juce::Point<float> MorphMap::getCursorCentre() const { return toPixels(cursor_.x, cursor_.y); }

// Dots are remembered by name, not index: the list grows, shrinks and is replaced on every refresh, and names are
// unique. Untouched dots keep list order underneath.
std::vector<int> MorphMap::getStackOrder() const {
    return pointStackOrder((int)dots_.size(), [this](int i) {
        const auto at = std::find(raised_.begin(), raised_.end(), dots_[(size_t)i].name);
        return at == raised_.end() ? 0 : 1 + (int)(at - raised_.begin());
    });
}

void MorphMap::raise(int index) {
    if (index < 0 || index >= (int)dots_.size())
        return;
    const auto& name = dots_[(size_t)index].name;
    if (!raised_.empty() && raised_.back() == name)
        return;
    std::erase(raised_, name);
    raised_.push_back(name);
    repaint();
}

// A rename (same count, a new name in an old name's place) keeps its level; a dot that went is forgotten.
void MorphMap::keepStack(const std::vector<Dot>& before) {
    const auto has = [](const std::vector<Dot>& list, const juce::String& name) {
        return std::any_of(list.begin(), list.end(), [&](const Dot& d) { return d.name == name; });
    };
    if (before.size() == dots_.size())
        for (size_t i = 0; i < dots_.size(); ++i)
            if (!has(before, dots_[i].name) && !has(dots_, before[i].name))
                std::replace(raised_.begin(), raised_.end(), before[i].name, dots_[i].name);
    std::erase_if(raised_, [&](const juce::String& name) { return !has(dots_, name); });
}

// What is seen is what is grabbed: the topmost dot drawn over the point, else the nearest within the grab radius.
int MorphMap::dotAt(juce::Point<float> point) const {
    return pickStacked(
        getStackOrder(), point, [this](int i) { return getDotCentre(i); },
        [this](int i) { return kDotRadius + 1.0f + (i == selected_ ? kDotRingGap : 0.0f); },
        [point](int, juce::Point<float> centre) { return centre.getDistanceFrom(point) <= kHitRadius; });
}

bool MorphMap::cursorAt(juce::Point<float> point) const {
    return cursorVisible_ && getCursorCentre().getDistanceFrom(point) <= kHitRadius;
}

// ---------------------------------------------------------------------------------------------------------------
// Content
// ---------------------------------------------------------------------------------------------------------------

void MorphMap::setDots(std::vector<Dot> dots, bool glideMoved, bool keepSelection) {
    const bool picked = ColourPick::takeSince(colourPickSeen_) && dots.size() == dots_.size();
    const auto drawnBefore = picked ? drawnDotColours() : std::vector<juce::Colour>();
    auto before = std::move(dots_);
    dots_ = std::move(dots);
    keepStack(before);
    startMoveGlide(before, glideMoved);
    if (picked)
        easePickedColours(drawnBefore);
    startDotMotion(before);
    const bool wasOnCursor = cursorSelected_;
    const bool returned = followSelectedShape(before, glideMoved && !keepSelection);
    if (renameEditor_ != nullptr)
        endRename(false);
    startModFade();
    // A keyboard user on a dot or the cursor (where Delete leaves them) follows the selection to the returned dot;
    // focus outside the map stays put. rebuildStops() moves a focused dot along by itself.
    const bool onTheCursor = cursorStop_->hasKeyboardFocus(false);
    rebuildStops();
    if (returned && onTheCursor)
        takeFocus(selectionStop());
    repaint();
    if (wasOnCursor != cursorSelected_ && onCursorSelected)
        onCursorSelected(cursorSelected_);
}

// The selection is a shape, not a place in the list: another dot coming or going never changes which shape is
// selected, and a rename keeps it. When the selected shape itself goes, the cursor is selected (a map without one
// takes the neighbour). An undo that brings a dot back stands on it: then true. Names are unique.
bool MorphMap::followSelectedShape(const std::vector<Dot>& before, bool restored) {
    const auto indexIn = [](const std::vector<Dot>& list, const juce::String& name) {
        const auto at = std::find_if(list.begin(), list.end(), [&](const Dot& d) { return d.name == name; });
        return at == list.end() ? -1 : (int)(at - list.begin());
    };
    if (restored && !before.empty() && dots_.size() > before.size())
        for (int i = 0; i < (int)dots_.size(); ++i)
            if (indexIn(before, dots_[(size_t)i].name) < 0) {
                selected_ = i;
                cursorSelected_ = false;
                raise(i);
                return true;
            }
    if (selected_ < 0)
        return false;
    const int last = (int)dots_.size() - 1;
    if (selected_ >= (int)before.size()) {
        selected_ = juce::jmin(selected_, last);
        return false;
    }
    const auto& name = before[(size_t)selected_].name;
    if (selected_ <= last && dots_[(size_t)selected_].name == name)
        return false;
    if (const int moved = indexIn(dots_, name); moved >= 0) {
        selected_ = moved;
        return false;
    }
    if (before.size() == dots_.size() && indexIn(before, dots_[(size_t)selected_].name) < 0)
        return false; // renamed in place
    selected_ = cursorVisible_ ? -1 : juce::jmin(selected_, last);
    cursorSelected_ = cursorVisible_ && !dots_.empty();
    return false;
}

void MorphMap::setCursor(float x, float y, bool glide) {
    const auto before = getDrawnCursor();
    cursor_ = {juce::jlimit(kMapMin, kMapMax, x), juce::jlimit(kMapMin, kMapMax, y)};
    moveTween_.forceAnimateForTest(animatesOffScreenForTest());
    if (glide)
        moveTween_.retarget(kCursorKey, before, cursor_, true);
    else
        moveTween_.erase(kCursorKey);
    layoutStops();
    refreshStopNames();
    cursorNamesStale_ = false;
    repaint();
}

// A frame of a modulated cursor: a title change notifies the screen reader, and at display rate that would flood it,
// so the names catch up once the cursor rests (or on the owner's slower tick).
void MorphMap::followCursor(float x, float y) {
    cursor_ = {juce::jlimit(kMapMin, kMapMax, x), juce::jlimit(kMapMin, kMapMax, y)};
    moveTween_.erase(kCursorKey);
    layoutStops();
    cursorNamesStale_ = true;
    repaint();
}

void MorphMap::flushCursorNames() {
    if (!cursorNamesStale_)
        return;
    cursorNamesStale_ = false;
    refreshStopNames();
}

void MorphMap::setCursorVisible(bool visible) {
    cursorVisible_ = visible;
    if (!visible)
        hideReadout();
    cursorStop_->setVisible(visible);
    stripStops_[0]->setVisible(visible);
    stripStops_[1]->setVisible(visible);
    updateDepthStop();
    repaint();
}

void MorphMap::setSelected(int index) {
    index = juce::jlimit(-1, (int)dots_.size() - 1, index);
    raise(index); // also when unchanged: picking it again brings it back on top
    if (index == selected_ && !(index >= 0 && cursorSelected_))
        return;
    selected_ = index;
    if (index >= 0)
        cursorSelected_ = false;
    startModFade();
    refreshStopNames();
    repaint();
}

void MorphMap::selectCursor() {
    if (cursorSelected_ && selected_ < 0)
        return;
    selected_ = -1;
    const bool changed = !cursorSelected_;
    cursorSelected_ = true;
    startModFade();
    refreshStopNames();
    repaint();
    if (changed && onCursorSelected)
        onCursorSelected(true);
}

void MorphMap::setShowLabels(bool show) {
    showLabels_ = show;
    repaint();
}

/** One stop per dot, in dot order (their explicit focus orders put them before the cursor's). The stops that are
    already there are kept: a key step refreshes the map, and replacing the focused stop would drop keyboard focus
    after every step. Only the missing ones are created and the surplus ones removed from the end; if the focused
    stop is one of those, or its dot is no longer the selected one, focus follows the selection: the dot, else the
    cursor (or the map when there is neither). Landing on a neighbour would select a shape nobody chose. */
void MorphMap::rebuildStops() {
    int focusedIndex = -1;
    for (int i = 0; i < (int)dotStops_.size(); ++i)
        if (dotStops_[(size_t)i]->hasKeyboardFocus(false))
            focusedIndex = i;
    const int wanted = (int)dots_.size();
    if (glide_.isHeld() && glideStopIndex_ >= wanted)
        endGlide();
    while ((int)dotStops_.size() > wanted)
        dotStops_.pop_back();
    for (int i = (int)dotStops_.size(); i < wanted; ++i) {
        auto stop = std::make_unique<Stop>(*this, i);
        stop->setExplicitFocusOrder(i + 1);
        addAndMakeVisible(*stop);
        dotStops_.push_back(std::move(stop));
    }
    layoutStops();
    refreshStopNames();
    if (focusedIndex >= 0 && focusedIndex != selected_)
        takeFocus(selectionStop());
}

juce::Component& MorphMap::selectionStop() {
    if (selected_ >= 0 && selected_ < (int)dotStops_.size())
        return *dotStops_[(size_t)selected_];
    return cursorVisible_ ? static_cast<juce::Component&>(*cursorStop_) : *this;
}

// Each stop sits where its dot or the cursor is drawn, so the focus ring is on the dot while an undo glide runs. A
// glide dropped by a count change lays out before rebuildStops(): only the stops that still have a dot move.
void MorphMap::layoutStops() {
    for (int i = 0; i < (int)std::min(dotStops_.size(), dots_.size()); ++i)
        dotStops_[(size_t)i]->placeAt(toPixels(getDrawnDot(i).x, getDrawnDot(i).y));
    cursorStop_->placeAt(toPixels(getDrawnCursor().x, getDrawnCursor().y));
    stripStops_[0]->placeOver(getStripBounds(Axis::X).expanded(2.0f));
    stripStops_[1]->placeOver(getStripBounds(Axis::Y).expanded(2.0f));
    updateDepthStop();
}

void MorphMap::resized() {
    layoutStops();
    repaint();
}

// ---------------------------------------------------------------------------------------------------------------
// Cables
// ---------------------------------------------------------------------------------------------------------------

juce::Rectangle<float> MorphMap::getStripBounds(Axis axis) const {
    const auto plot = getPlotArea();
    const auto travel = getTravelArea();
    constexpr float kT = (float)kStripThickness;
    if (axis == Axis::X)
        return {travel.getX(), plot.getBottom() + kStripGap, travel.getWidth(), kT};
    if (axis == Axis::Y)
        return {plot.getX() - kStripGap - kT, travel.getY(), kT, travel.getHeight()};
    if (axis == Axis::None)
        return {};
    return getHiddenStripBounds((int)axis - (int)Axis::Z); // grows out of the plot's right edge
}

MorphMap::Axis MorphMap::stripAt(juce::Point<float> point) const {
    if (getStripBounds(Axis::X).expanded(2.0f).contains(point))
        return Axis::X;
    if (getStripBounds(Axis::Y).expanded(2.0f).contains(point))
        return Axis::Y;
    for (int axis = 0; depthOn_ && axis < kHiddenAxes; ++axis)
        if (isAxisShown(axis) && getHiddenStripBounds(axis).expanded(2.0f).contains(point))
            return static_cast<Axis>((int)Axis::Z + axis);
    return Axis::None;
}

/** Past the modulation bar by half the menu point's room and a gap. */
juce::Point<float> MorphMap::stripAnchor(Axis axis) const {
    const auto strip = getStripBounds(axis);
    const auto track = getModBarTrack(axis);
    const float push = kDotGap + kStripMenuRoom * 0.5f;
    if (axis == Axis::X)
        return {strip.getCentreX(), track.getBottom() + push};
    if (axis == Axis::Y)
        return {track.getX() - push, strip.getCentreY()};
    if (axis != Axis::None)
        return {track.getRight() + push, strip.getCentreY()};
    return getLocalBounds().toFloat().getCentre();
}

juce::Rectangle<float> MorphMap::getModBarTrack(Axis axis) const {
    const auto strip = getStripBounds(axis);
    if (axis == Axis::X)
        return {strip.getX(), strip.getBottom() + kBarGap, strip.getWidth(), kModBarThickness};
    if (axis == Axis::Y)
        return {strip.getX() - kBarGap - kModBarThickness, strip.getY(), kModBarThickness, strip.getHeight()};
    if (axis != Axis::None && !strip.isEmpty())
        return {strip.getRight() + kBarGap, strip.getY(), kModBarThickness * reveal_, strip.getHeight()};
    return {};
}

juce::Rectangle<float> MorphMap::getModBarBetween(Axis axis, float fromNorm, float toNorm) const {
    const auto track = getModBarTrack(axis);
    if (axis == Axis::X) {
        const float a = track.getX() + track.getWidth() * fromNorm;
        const float b = track.getX() + track.getWidth() * toNorm;
        return {std::min(a, b), track.getY(), std::abs(a - b), track.getHeight()};
    }
    if (axis == Axis::Y) {
        const float a = track.getY() + track.getHeight() * fromNorm;
        const float b = track.getY() + track.getHeight() * toNorm;
        return {track.getX(), std::min(a, b), track.getWidth(), std::abs(a - b)};
    }
    if (axis != Axis::None) { // fills from the bottom
        const float a = track.getBottom() - track.getHeight() * fromNorm;
        const float b = track.getBottom() - track.getHeight() * toNorm;
        return {track.getX(), std::min(a, b), track.getWidth(), std::abs(a - b)};
    }
    return {};
}

void MorphMap::setStripModulation(Axis axis, std::vector<StripModulation> modulation) {
    if (axis == Axis::None)
        return;
    auto& held = stripModulation_[(int)axis - 1];
    if (held == modulation)
        return;
    held = std::move(modulation);
    repaint();
}

const std::vector<MorphMap::StripModulation>& MorphMap::getStripModulation(Axis axis) const {
    static const std::vector<StripModulation> none;
    return axis == Axis::None ? none : stripModulation_[(int)axis - 1];
}

// ---------------------------------------------------------------------------------------------------------------
// Pointer
// ---------------------------------------------------------------------------------------------------------------

// Both halves of the selection are final before anyone is told, so a listener never reads a state in between.
void MorphMap::select(int index) {
    const bool wasOnCursor = cursorSelected_;
    const int previous = selected_;
    setSelected(index);
    if (wasOnCursor && !cursorSelected_ && onCursorSelected)
        onCursorSelected(false);
    if (selected_ != previous && selected_ == index && index >= 0 && onSelect)
        onSelect(index);
}

/** Focus can only move to a component that is on screen. */
void MorphMap::takeFocus(juce::Component& target) {
    if (isShowing())
        target.grabKeyboardFocus();
}

/** A press picks what it is on (the cursor wins over a dot beneath it) and takes keyboard focus there; the
    gesture bracket opens on the first real movement, so a plain click never reaches the undo stack. */
void MorphMap::mouseDown(const juce::MouseEvent& e) {
    if (renameEditor_ != nullptr)
        endRename(true);
    doubleClick_->press(e);
    drag_ = Drag::None;
    dragMoved_ = false;
    gestureOpen_ = false;
    const int dot = dotAt(e.position);
    const bool onCursor = cursorAt(e.position);

    if (e.mods.isPopupMenu()) {
        const auto giveKeysTo = [this](juce::Component& part) {
            takeFocus(part);
            rightPressIsOn(part);
        };
        if (dot >= 0 && !onCursor) {
            giveKeysTo(*dotStops_[(size_t)dot]);
            select(dot);
            showDotMenu(dot);
        } else if (const Axis strip = stripAt(e.position); strip != Axis::None && cursorVisible_) {
            giveKeysTo(*stripStops_[(int)strip - 1]);
            showStripMenu(strip);
        } else if (onCursor) {
            giveKeysTo(*cursorStop_);
            selectCursor();
        } else {
            giveKeysTo(*this);
            if (extendMenu)
                showBackgroundMenu();
        }
        return;
    }
    if (const Axis strip = stripAt(e.position); strip != Axis::None && cursorVisible_) {
        endWheelGesture();
        takeFocus(*stripStops_[(int)strip - 1]);
        const bool hidden = strip >= Axis::Z;
        if (hidden && !isAxisActive((int)strip - (int)Axis::Z)) {
            drag_ = Drag::Empty; // a greyed bar takes the focus and nothing else
            return;
        }
        drag_ = Drag::Strip;
        dragAxis_ = strip;
        gestureOpen_ = true;
        dragMoved_ = true;
        gestureAxis_ = hidden ? (int)strip - (int)Axis::Z : 0;
        dragGesture_ = hidden ? depthGesture() : Gesture::Cursor;
        if (onGestureStart)
            onGestureStart(dragGesture_);
        moveToStrip(strip, e.position);
    } else if (onCursor) {
        drag_ = Drag::Cursor;
        grabOffset_ = getCursorCentre() - e.position;
        takeFocus(*cursorStop_);
        selectCursor();
        showReadout(ReadoutFor::Cursor);
    } else if (dot >= 0) {
        drag_ = Drag::Dot;
        dragIndex_ = dot;
        grabOffset_ = getDotCentre(dot) - e.position;
        takeFocus(*dotStops_[(size_t)dot]);
        select(dot);
        showReadout(ReadoutFor::Dot, dot);
    } else if (!addDotOnPress(e)) {
        drag_ = Drag::Empty;
        takeFocus(*this);
    }
}

void MorphMap::mouseDrag(const juce::MouseEvent& e) {
    doubleClick_->drag(e);
    if (drag_ == Drag::Strip) {
        moveToStrip(dragAxis_, e.position);
        return;
    }
    if ((drag_ != Drag::Dot && drag_ != Drag::Cursor) || doubleClick_->waitsForDrag())
        return;
    const auto to = toMap(e.position + grabOffset_);
    if (!dragMoved_) {
        dragMoved_ = true;
        gestureOpen_ = true;
        dragGesture_ = drag_ == Drag::Dot ? Gesture::Dot : Gesture::Cursor;
        if (onGestureStart)
            onGestureStart(dragGesture_);
    }
    if (drag_ == Drag::Cursor)
        moveCursor(to);
    else
        moveDot(dragIndex_, to);
}

void MorphMap::mouseUp(const juce::MouseEvent& e) {
    drag_ = Drag::None;
    hideReadout();
    if (gestureOpen_) {
        gestureOpen_ = false;
        if (onGestureEnd)
            onGestureEnd(dragGesture_);
        return;
    }
}

/** Double-click on a dot deletes it (one always stays); on empty space its second press has added one (addDotOnPress).
    A single click does neither. */
void MorphMap::mouseDoubleClick(const juce::MouseEvent& e) {
    if (doubleClick_->isHandled(e))
        return;
    if (e.mods.isPopupMenu() || stripAt(e.position) != Axis::None || cursorAt(e.position))
        return;
    if (const int dot = dotAt(e.position); dot >= 0 && (!canDeleteDot || canDeleteDot()))
        deleteDotAndRefocus(dot);
}

void MorphMap::mouseMove(const juce::MouseEvent& e) {
    const bool overThing = cursorAt(e.position) || dotAt(e.position) >= 0;
    setMouseCursor(overThing ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

void MorphMap::moveDot(int index, juce::Point<float> to) {
    if (index < 0 || index >= (int)dots_.size())
        return;
    raise(index);
    moveTween_.erase(index);
    dots_[(size_t)index].x = to.x;
    dots_[(size_t)index].y = to.y;
    layoutStops();
    refreshStopNames();
    refreshReadoutText();
    repaint();
    if (onDotMoved)
        onDotMoved(index, to.x, to.y);
}

/** A press or drag on a slider sets that one coordinate of the cursor from the pointer along the strip. */
void MorphMap::moveToStrip(Axis axis, juce::Point<float> pixels) {
    if (axis >= Axis::Z) {
        const auto travel = getTravelArea();
        readoutAxis_ = (int)axis - (int)Axis::Z;
        moveDepth(juce::jlimit(0.0f, 1.0f, (travel.getBottom() - pixels.y) / juce::jmax(1.0f, travel.getHeight())),
                  readoutAxis_);
        showReadout(ReadoutFor::StripZ);
        return;
    }
    const auto mapped = toMap(pixels);
    moveCursor(axis == Axis::X ? juce::Point<float>{mapped.x, cursor_.y} : juce::Point<float>{cursor_.x, mapped.y});
    showReadout(axis == Axis::X ? ReadoutFor::StripX : ReadoutFor::StripY);
}

void MorphMap::moveCursor(juce::Point<float> to) {
    moveTween_.erase(kCursorKey);
    cursor_ = to;
    layoutStops();
    refreshStopNames();
    refreshReadoutText();
    repaint();
    if (onCursorMoved)
        onCursorMoved(to.x, to.y);
}

// ---------------------------------------------------------------------------------------------------------------
// Dot motion: a dot that is added (or restored by an undo) grows in with the 8% bounce and a removed one shrinks out
// where it was (docs/layout/animation.md, "Motion rules"). Dots are keyed by name, which the shape list keeps unique,
// so an undone delete is the same dot coming back. One AnimationDriver runs all of it for a finite time.
// ---------------------------------------------------------------------------------------------------------------

namespace {
constexpr double kGrowMs = control_motion::kGrowMs;
constexpr double kShrinkOutMs = 180.0;
constexpr double kRunMs = kGrowMs;

bool& animateOffScreen() {
    static bool value = false;
    return value;
}
} // namespace

void MorphMap::setAnimateOffScreenForTest(bool animate) { animateOffScreen() = animate; }

bool MorphMap::animatesOffScreenForTest() { return animateOffScreen(); }

const MorphMap::DotMotion* MorphMap::growingMotion(int index) const {
    if (index < 0 || index >= (int)dots_.size())
        return nullptr;
    for (const auto& m : motions_)
        if (!m.leaving && m.id == dots_[(size_t)index].name)
            return &m;
    return nullptr;
}

float MorphMap::getDotScale(int index) const {
    const auto* m = growingMotion(index);
    return m == nullptr || motionReduced_ ? 1.0f : control_motion::growScale(m->progress);
}

float MorphMap::getDotAlpha(int index) const {
    const auto* m = growingMotion(index);
    return m == nullptr || !motionReduced_ ? 1.0f : juce::jlimit(0.0f, 1.0f, easeOutCubic(m->progress));
}

int MorphMap::getNumLeavingDots() const noexcept {
    return (int)std::count_if(motions_.begin(), motions_.end(), [](const auto& m) { return m.leaving; });
}

bool MorphMap::isMoving() const noexcept { return !motions_.empty(); }

/** Called with the dots as they were just before `setDots`. One dot more or fewer anywhere, or several at the end of
    the list, is a motion; any other change (a rename, a move, a whole new list, the first fill) lands at once. A
    running motion carries on from where each dot is (an interrupted shrink does not restart). */
void MorphMap::startDotMotion(const std::vector<Dot>& before) {
    if (animationsOff() || (!isShowing() && !animateOffScreen()))
        return endMotion();
    if (before.empty() || dots_.size() == before.size())
        return;
    const bool added = dots_.size() > before.size();
    const auto& larger = added ? dots_ : before;
    const auto& smaller = added ? before : dots_;
    const size_t extra = larger.size() - smaller.size();
    size_t at = 0;
    while (at < smaller.size() && larger[at].name == smaller[at].name)
        ++at;
    if (extra > 1 && at != smaller.size())
        return;
    for (size_t i = at; i < smaller.size(); ++i)
        if (larger[i + extra].name != smaller[i].name)
            return;

    motionReduced_ = prefersReducedMotion();
    for (size_t n = at; n < at + extra; ++n) {
        const auto& dot = larger[n];
        std::erase_if(motions_, [&](const auto& m) { return m.id == dot.name; });
        DotMotion motion;
        motion.id = dot.name;
        motion.leaving = !added;
        motion.dot = dot;
        motion.colourIndex = morphColourSlot(dot.colourSlot, (int)n);
        motions_.push_back(std::move(motion));
    }

    motionLastMs_ = 0.0;
    motionDriver_.start(
        motionUpdater_, kRunMs, [](float t) { return t; }, [this](float t) { motionFrame((double)t * kRunMs); },
        [this] { endMotion(); });
}

void MorphMap::motionFrame(double elapsedMs) {
    const double dt = elapsedMs - motionLastMs_;
    motionLastMs_ = elapsedMs;
    for (auto& m : motions_) {
        const double duration = motionReduced_ ? control_motion::kReducedMs : (m.leaving ? kShrinkOutMs : kGrowMs);
        m.progress = juce::jmin(1.0f, m.progress + (float)(dt / duration));
    }
    std::erase_if(motions_, [](const auto& m) { return m.progress >= 1.0f; });
    repaint();
}

void MorphMap::endMotion() {
    motionDriver_.stop(motionUpdater_);
    motions_.clear();
    repaint();
}

void MorphMap::stepMotionForTest(double ms) { motionDriver_.stepForTest(ms); }

// `e` landed on no dot, no cursor and no strip in use. The new dot's stop takes the keys, so Delete removes it at once.
bool MorphMap::addDotOnPress(const juce::MouseEvent& e) {
    if (!onAddAt || !doubleClick_->isSecondPress() || stripAt(e.position) != Axis::None)
        return false;
    const int before = (int)dots_.size();
    const auto at = toMap(e.position);
    dragGesture_ = Gesture::Dot;
    if (onGestureStart)
        onGestureStart(dragGesture_);
    onAddAt(at.x, at.y);
    if ((int)dots_.size() <= before || selected_ < 0 || selected_ >= (int)dotStops_.size()) {
        if (onGestureEnd)
            onGestureEnd(dragGesture_);
        return false; // the list is full
    }
    doubleClick_->added();
    gestureOpen_ = true;
    dragMoved_ = true;
    drag_ = Drag::Dot;
    dragIndex_ = selected_;
    grabOffset_ = getDotCentre(dragIndex_) - e.position;
    takeFocus(*dotStops_[(size_t)dragIndex_]);
    showReadout(ReadoutFor::Dot, dragIndex_);
    return true;
}

} // namespace synth::ui
