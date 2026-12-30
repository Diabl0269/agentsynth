#pragma once

// ShownShapeCurve.h -- one curve editor showing what ShapeMapController::shownShape() names: a shape of the list, which
// it edits as undo steps, or the blend at the morph cursor, read only. The cards' curves and the shape window's all
// go through it, so they follow one rule.
#include "ShapeListAdapter.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include <functional>
#include <optional>

namespace synth::ui {

class ShapeMapController;

class ShownShapeCurve {
public:
    /** Takes over the editor's edit and gesture callbacks until it goes. All three must outlive it. Message thread
     * only.
     */
    ShownShapeCurve(CurveEditorComponent& editor, ShapeMapController& controller, ShapeListAdapter& adapter);
    ~ShownShapeCurve();

    /** What the curve shows, or something its owner writes about it (a name, a colour, the count), changed. */
    std::function<void()> onShownChanged;
    /** An edit on the curve was written to the list. */
    std::function<void()> onEdited;
    /** A gesture on the curve is about to open (true, before its undo bracket) or has closed (false). */
    std::function<void(bool)> onGesture;
    /** The editor's screen-reader description, before the part that names the shape or the blend. */
    void setDescription(const juce::String& text);

    /** The shape on screen, or -1 for the blend. */
    int shape() const { return shown_; }
    bool isBlend() const { return shown_ < 0; }
    /** A drag on the curve or a run is open. */
    bool isGestureOpen() const noexcept { return gestureOpen_; }
    /** Re-reads the selection, the list and the cursor. Costs nothing while none of them moved. */
    void sync();
    /** The dashed line of what plays, behind an edited shape. */
    void setBlendLineShown(bool shown);
    bool isBlendLineShown() const noexcept { return blendLine_; }
    /** A run of changes made beside the curve (typing its formula), one undo step: begin, a curve each time, end. They
     *  go to the shape shown at the start, which stays shown until the end. Does nothing on the blend. */
    void beginRun();
    void setRunCurve(const LfoCustomWave& curve);
    void endRun();
    /** Changes the shown shape's curve as one undo step; false, with the read-only hint, on the blend. */
    bool edit(const std::function<void(LfoCustomWave&)>& change);

private:
    struct Read {
        int shown = -1;
        int generation = 0;
        ShapeCursor cursor;
        bool operator==(const Read&) const = default;
    };
    Read read() const;
    void load(const Read& now);
    void write();
    void writeCurve(const LfoCustomWave& curve);
    void syncMarker(const Read& now);
    bool listUnchangedFor(const std::vector<ShapeItem>& shapes) const;
    void describe();

    CurveEditorComponent& editor_;
    ShapeMapController& controller_;
    ShapeListAdapter& adapter_;
    RestoreWatch watch_;
    std::optional<Read> last_;
    std::optional<Read> lastReference_;
    LfoCustomWave lastCurve_;
    int shown_ = -1;
    juce::String description_;
    int count_ = 0;     ///< the list's length and the shown shape's name at the last load: an edit
    juce::String name_; ///< made on them must not land on another shape
    bool gestureOpen_ = false;
    bool blendLine_ = false;
};

} // namespace synth::ui
