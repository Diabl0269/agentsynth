#pragma once

#include "UI/Layout/FadeAmount.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShape.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

class SmoothRow;

// The pen's shape flyout: a vertical list of Draw shapes (icon, name, shortcut hint; optionally a Select row above
// them, see setSelectRow, and a Smooth row below them while Noise is current, see setSmoothControl; Formula, where a
// host lists it last, sits under a rule and reads "Draw your own...", since picking it opens a box) in a
// juce::CallOutBox under the Draw button, on an opaque themed panel (the window colour and the theme's border). The
// current shape's row is lit. Click, Enter or Space picks a row; Up/Down (wrapping), Home/End move; Escape closes (the
// box that hosts it, see launchPopover). A shape's own chord (Shift+<n>, or its rebinding) picks it; any other
// Shift+digit closes the menu. Message thread only.
class DrawShapeFlyout : public juce::Component {
public:
    static constexpr int kRowHeight = 30;
    static constexpr int kWidth = 200;

    using HintFn = std::function<juce::String(DrawShape)>;

    /** `hintFor` gives a row's shortcut text ("Shift+3", or empty); `onPick` runs after the flyout has closed. */
    DrawShapeFlyout(DrawShape current, HintFn hintFor, std::function<void(DrawShape)> onPick,
                    std::vector<DrawShape> shapes = {kAllDrawShapes.begin(), kAllDrawShapes.end()});
    ~DrawShapeFlyout() override;

    /** Which shape a key chord picks (the panel's own shape-key bindings), or none. Optional. */
    using ShapeForKeyFn = std::function<std::optional<DrawShape>(const juce::KeyPress&)>;
    void setShapeForKey(ShapeForKeyFn fn) { shapeForKey_ = std::move(fn); }

    /** An optional "Select" (plain cursor) row above the shapes, for a host whose pen can be put down from the list.
     *  `current` lights it instead of a shape row; keyboard focus still starts on the shape given as current. */
    struct SelectRow {
        juce::String hint;
        bool current = false;
        std::function<void()> onPick;
        std::function<bool(const juce::KeyPress&)> matches; ///< the key chord that picks Select; may be empty
    };
    /** Call once, before the flyout is shown: it grows by one row. */
    void setSelectRow(SelectRow row);
    /** The Smooth row under the list (0 to 1), there only while the current shape is Noise. Down from the last row
     *  reaches it, Left/Right change it. Call once, before the flyout is shown. */
    void setSmoothControl(double value, std::function<void(double)> onChange);
    SmoothRow* getSmoothRow() const noexcept { return smooth_.get(); }
    /** Closes the flyout, then reports Select. Does nothing without a Select row. */
    void pickSelect();
    /** The Select row, or null without one. */
    juce::Component* getSelectRow() const noexcept;
    bool isSelectRowFocused() const noexcept { return selectFocused_; }

    /** Picks `shape`: closes the flyout, then reports it. */
    void pick(DrawShape shape);

    DrawShape getCurrentShape() const noexcept { return current_; }
    /** The row that holds (or would hold, off screen) keyboard focus. */
    DrawShape getFocusedShape() const noexcept { return focused_; }
    juce::Component* getRow(DrawShape shape) const noexcept;
    juce::String getRowTooltip(DrawShape shape) const;
    /** Picks the row under a screen point (a press-hold-release that ends on the list). False when none is there. */
    bool pickAtScreenPoint(juce::Point<int> screenPoint);

    bool keyPressed(const juce::KeyPress& key) override;
    void parentHierarchyChanged() override;
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class Row;
    void moveFocus(int index);
    int numRows() const noexcept;
    int listHeight() const noexcept;
    int numStops() const noexcept;
    int focusedIndex() const noexcept;
    Row* rowAt(int index) const noexcept;
    void pickFocused();

    DrawShape current_;
    DrawShape focused_;
    std::function<void(DrawShape)> onPick_;
    ShapeForKeyFn shapeForKey_;
    std::array<std::unique_ptr<Row>, kDrawShapeCount> rows_;
    SelectRow select_;
    std::unique_ptr<Row> selectRow_;
    bool selectFocused_ = false;
    std::vector<DrawShape> shapes_;
    std::unique_ptr<SmoothRow> smooth_;
    bool smoothFocused_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrawShapeFlyout)
};

namespace test_hooks {
/** When set, opening the pen's flyout hands the content here instead of launching a CallOutBox (which cannot open
 *  in a headless test). The test keeps the pointer alive. */
std::function<void(std::unique_ptr<DrawShapeFlyout>)>& drawShapeFlyoutHookForTest();
} // namespace test_hooks

} // namespace synth::ui
