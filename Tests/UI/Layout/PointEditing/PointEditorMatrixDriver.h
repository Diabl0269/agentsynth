// PointEditorMatrixDriver.h -- what the point editor behaviour matrix drives. One PointDriver per editor (a row), each
// wrapping the real component in its real host and delivering real key and mouse events to its own handlers; the
// probes in PointEditorMatrixProbes.cpp are written once against this interface, so every editor runs the same script.
// A driver never asserts: a probe reports what it saw and the matrix compares that with its expectations.
#pragma once

#include "DoubleClickSequence.h"
#include <cmath>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace synth::ui {
class PointZoomView;
}

namespace point_matrix {

constexpr int kShift = juce::ModifierKeys::shiftModifier;
constexpr int kAlt = juce::ModifierKeys::altModifier;
constexpr int kCmd = juce::ModifierKeys::commandModifier;

inline juce::KeyPress keyOf(int code, int mods = 0) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); }

/** The clock and keys a hold sees: the probes set them, the editor's injected key host reads them. */
struct HoldKeys {
    double now = 1000.0;
    std::set<int> down;
    bool shift = false;
    bool alt = false;
};

/** How a key hold is reached on an editor: its injected key host, one frame, and the end of the hold. */
struct HoldHooks {
    std::shared_ptr<HoldKeys> keys = std::make_shared<HoldKeys>();
    std::function<void()> install;
    std::function<void()> tick;
    std::function<bool()> active;
    std::function<void()> keyUp;
    double tapMs = 0.0; ///< the clock offset past which the glide proper runs
};

/** The segment between two dots, for the bend drag: where a press lands on its half-way point (the surface's own
 *  coordinates), the curve's value there now, and the straight line's value there. A bigger number is higher. */
struct SegmentProbe {
    juce::Point<float> mid;
    std::function<double()> midValue;
    double chord = 0.0;
};

/** An editor that draws a line through its points: the line as drawn now (left to right, in the surface's own
 *  coordinates) and the clock of its glide, stepped like AnimationDriver::stepForTest. Getting the hooks makes the
 *  editor animate off screen. */
struct LineHooks {
    std::function<std::vector<juce::Point<float>>()> drawn;
    std::function<void(double)> stepTo;
};

class PointDriver {
public:
    virtual ~PointDriver() = default;

    virtual juce::Component& surface() = 0;
    /** The points that can be picked, in order along the editor's line (a curve's pinned ends are not points). */
    virtual int points() const = 0;
    /** How many are selected, and the one the keys act on (-1 for none). */
    virtual int selected() const = 0;
    virtual int selectedIndex() const = 0;
    virtual bool selectedDot(int point) const = 0;
    /** Along the ordered axis (time, frequency, map x) and up the value axis (a bigger number is higher on screen). */
    virtual double position(int point) const = 0;
    virtual double value(int point) const = 0;
    /** Where the point is drawn, in the surface's own coordinates. */
    virtual juce::Point<float> dot(int point) = 0;
    /** The same while a drag holds the point (an editor may freeze its range until the release). */
    virtual juce::Point<float> heldDot(int point) { return dot(point); }
    /** How many undo steps the edits so far made. */
    virtual int editSteps() const = 0;
    /** Cmd+Z and Cmd+Shift+Z through the editor's real undo manager; false when the host has none. */
    virtual bool undo() { return false; }
    virtual bool redo() { return false; }

    /** A key delivered to whatever takes it (the editor, or the focused dot's stop). */
    virtual bool key(int code, int mods) = 0;
    /** Cmd+D, as it reaches the editor (a lane gets it as the app's edit command). */
    virtual bool duplicate() { return key('D', kCmd); }
    /** The key that moves the selection along `code`'s arrow (Alt+arrow; the morph map's own plain arrow). */
    virtual bool moveKey(int code) { return key(code, kAlt); }
    /** The most one tap of the move key may move the point, in position() and value() units: the first step of a
     *  keyboard move stays fine (the "tap-is-fine" column). */
    struct TapLimit {
        double position = 0.012; // about a hundredth of the axis (the curve editors and the morph map step by that)
        double value = 0.012;
    };
    virtual TapLimit tapLimit() const { return {}; }
    /** The point the move probes use: one whose position and value can both change. */
    virtual int movePoint() const { return 1; }
    /** Whether the points run in order along one axis (the morph map's do not). */
    virtual bool ordered() const { return true; }
    /** Where the move probes read the point while a key is held (a lane previews before it commits). */
    // Re-lays the points so slot order no longer follows axis order (an editor whose points are numbered slots);
    // false when the editor has no such numbering.
    virtual bool renumberPoints() { return false; }
    /** Whether removing the selected point selects the next one; false where it leaves none selected (the morph map,
     *  whose cursor takes over). */
    virtual bool deleteSelectsNext() const { return true; }
    // A floating value readout over a dot, for the editors that draw one: whether it shows now, and the pointer
    // moving onto a dot and off it.
    virtual bool floatingReadoutShowing() { return false; }
    virtual void hoverPoint(int /*point*/) {}
    virtual void leavePoint() {}
    virtual double heldPosition(int point) const { return position(point); }
    virtual double heldValue(int point) const { return value(point); }
    virtual std::optional<HoldHooks> hold() { return std::nullopt; }
    /** A rising or falling segment that can be bent by dragging its middle; nullopt when the editor has none. */
    virtual std::optional<SegmentProbe> segment(bool /*rising*/) { return std::nullopt; }
    /** The drawn line, for an editor that draws one through its points; nullopt when it draws none. */
    virtual std::optional<LineHooks> line() { return std::nullopt; }
    /** A point of the editor that is empty space for a double-click. */
    virtual juce::Point<float> emptySpot() { return {(dot(0).x + dot(1).x) * 0.5f, 2.0f}; }
    /** Right-clicks a point and returns the screen area the menu it opened would sit at; nullopt when none opened. */
    virtual std::optional<juce::Rectangle<int>> rightClick(int point) = 0;
    /** The rows of the menu the last rightClick opened, when the driver can read them (a menu the editor's host owns,
     *  like the curve editor's, is not readable here: nullopt). */
    virtual std::optional<std::vector<std::string>> rightClickEntries() const { return std::nullopt; }
    /** The view of an editor that can zoom in, switched on as its window does; nullptr when it has none. */
    virtual synth::ui::PointZoomView* zoomView() { return nullptr; }
    /** Drags the point to the edge of the view: "" when the view scrolled with it, else what happened. An editor that
     *  zooms scrolls once it is zoomed in. */
    virtual std::string dragToEdge();

    // ---- the mouse, the same for every editor ----
    /** `clicks` is JUCE's count: 2 for the second press of a double-click. */
    void press(juce::Point<float> p, int mods = 0, int clicks = 1) {
        surface().mouseDown(event(p, juce::ModifierKeys::leftButtonModifier | mods, false, p, clicks));
        anchor_ = p;
    }
    void dragTo(juce::Point<float> p, int mods = 0) {
        surface().mouseDrag(event(p, juce::ModifierKeys::leftButtonModifier | mods, true, anchor_));
    }
    void release(juce::Point<float> p, int mods = 0, int clicks = 1, bool dragged = true) {
        surface().mouseUp(event(p, juce::ModifierKeys::leftButtonModifier | mods, dragged, anchor_, clicks));
    }
    void click(juce::Point<float> p, int mods = 0) {
        press(p, mods);
        surface().mouseUp(event(p, juce::ModifierKeys::leftButtonModifier | mods, false, p));
    }
    void doubleClick(juce::Point<float> p) { synth::ui::test::sendDoubleClick(surface(), p); }
    juce::MouseEvent clickEvent(juce::Point<float> p, int clicks) {
        return event(p, juce::ModifierKeys::leftButtonModifier, false, p, clicks);
    }
    void rightPress(juce::Point<float> p) {
        surface().mouseDown(event(p, juce::ModifierKeys::rightButtonModifier, false, p));
    }
    void wheel(juce::Point<float> p, float dx, float dy, int mods = 0) {
        juce::MouseWheelDetails details;
        details.deltaX = dx;
        details.deltaY = dy;
        details.isReversed = false;
        details.isSmooth = false;
        details.isInertial = false;
        surface().mouseWheelMove(event(p, mods, false, p), details);
    }
    void pinch(juce::Point<float> p, float factor) { surface().mouseMagnify(event(p, 0, false, p), factor); }
    /** Picks one point the way a click does. */
    virtual void selectPoint(int point) { click(dot(point)); }
    /** A press at `from` and a box drawn the way a hand draws it: the pointer goes to `via` (a thin box holding
     * nothing) and then walks to `to` in small steps, so the dots enter the box one at a time. */
    void boxWalk(juce::Point<float> from, juce::Point<float> via, juce::Point<float> to) {
        press(from);
        for (const auto& [a, b] : {std::pair{from, via}, std::pair{via, to}})
            for (int i = 1; i <= 24; ++i)
                dragTo(a + (b - a) * ((float)i / 24.0f));
        release(to);
    }
    /** A click whose pointer wobbles two pixels before the release: JUCE reports no drag for under four pixels, so the
     *  drag events carry the "not dragged" flag and the release is still a click. */
    void wobblyClick(juce::Point<float> p) {
        const int left = juce::ModifierKeys::leftButtonModifier;
        const auto to = p + juce::Point<float>(2.0f, 1.0f);
        surface().mouseDown(event(p, left, false, p));
        surface().mouseDrag(event(to, left, false, p));
        surface().mouseUp(event(to, left, false, p));
    }
    /** A box from the top edge left of point `first` to the bottom edge right of point `last`. */
    void box(int first, int last, int mods = 0) {
        const juce::Point<float> from(dot(first).x - 10.0f, 2.0f);
        const juce::Point<float> to(dot(last).x + 10.0f, (float)surface().getHeight() - 2.0f);
        press(from, mods);
        dragTo(to, mods);
        release(to, mods);
    }

protected:
    juce::MouseEvent event(juce::Point<float> p, int mods, bool dragged, juce::Point<float> anchor, int clicks = 1) {
        auto& comp = surface();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys(mods), 0.0f,
                                0.0f, 0.0f, 0.0f, 0.0f, &comp, &comp, juce::Time::getCurrentTime(), anchor,
                                juce::Time::getCurrentTime(), clicks, dragged);
    }

private:
    juce::Point<float> anchor_;
};

/** One row of the matrix: the editor, the class in Source it is, and a fresh driver for each cell. */
struct MatrixRow {
    std::string name;
    std::string sourceClass; ///< the component class the source scan must find; empty for a wrapper of another row's
    std::function<std::unique_ptr<PointDriver>()> make;
};

void addCurveRows(std::vector<MatrixRow>& rows);
void addLaneRows(std::vector<MatrixRow>& rows);
void addShapeWindowRows(std::vector<MatrixRow>& rows);
void addEqRows(std::vector<MatrixRow>& rows);

/** Every row, in the order the grid prints them. */
const std::vector<MatrixRow>& matrixRows();

} // namespace point_matrix
