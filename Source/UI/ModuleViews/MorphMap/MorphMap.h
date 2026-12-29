#pragma once

#include "MorphMapGlide.h"
#include "UI/Layout/KeyGlide/KeyGlideHost.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Layout/UIAnimation.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <span>
#include <vector>

class ShortcutManager;

namespace synth {
struct MorphNoteDot;
}

namespace synth::ui {

class ColourPickerPopup;
class DoubleClickPress;
class MorphMapNotes;
struct TweenColour;
class PointerChip;
class ReorderFramePump;

/** The Filter's morph map: one coloured dot per shape and a dark cursor dot, all on a square map whose
 *  coordinates run 0..1 (x to the right, y downwards). It edits nothing itself; every change is reported
 *  through the callbacks, so the module card and the shape editor window drive it the same way.
 *
 *  Pointer: drag a dot to move it, drag the cursor to blend, double-click empty space to add a shape there (on the
 *  second press, held it drags), double-click a dot to delete it (one always stays), right-click a dot for Edit /
 * Duplicate / Rename / Delete (a window that has no separate edit step hides Edit: `setEditItemShown`), right-click a
 * slider to ask its owner for the slider's control menu (`onStripMenu`). A dot added or restored grows in and a removed
 * one shrinks out, keyed by its name. Depth (3D, `set3D`): a third slider, Morph Z, fills from the bottom on the right
 * edge; the plot gives up `kDepthInset` px of width for it. It sets the ring's depth, or the selected dot's while a dot
 * is the selection
 *  (`depthTarget`). A dot's size and brightness follow its distance in depth from the ring. Page Up / Page Down step
 * the depth of a focused dot or the ring; the wheel does over the map in a window, and on a card only while one is
 * held.
 *
 *  Keyboard: the map, then each dot, then the cursor are Tab stops. On a dot or the cursor an arrow moves it one
 *  step (Shift for a bigger one); held, it glides on, slowly at first and faster the longer it is held (two arrows
 *  move diagonally, Shift is faster). Return on a dot opens its menu (Edit first), Delete removes it and focuses the
 * cursor, F2 renames it, Shift+F10 opens its menu; Escape returns focus to the map. A key step or a whole hold is one
 * gesture bracket, like a drag.
 *
 *  Sliders: a thin Morph X slider hugs the bottom edge and a Morph Y slider the left edge, each with its thumb at
 *  the cursor; the plot runs to the right edge, less a small margin. They are the cursor's other handles (the same
 *  callbacks, one coordinate at a time); a cable never lands on them (the card's Morph X / Morph Y knobs take it).
 *  Their Tab stops follow the cursor's; the arrows move them.
 *  Tab and Shift+Tab (the region cycle's keys) on a stop walk the stops in order: the dots by index, the cursor, the
 *  Morph X and Morph Y sliders; past either end they leave through the normal region cycle.
 *  Beside each slider runs a thin modulation bar, like a card fader's, that shows the modulation the knob's cables
 *  bring (`setStripModulation`), read-only: a press on it is a press on the map.
 */
class MorphMap
    : public juce::Component
    , public juce::TooltipClient
    , public KeyboardContextMenuProvider
    , public KeyboardColourProvider {
public:
    struct Dot {
        juce::String name;
        float x = 0.5f;
        float y = 0.5f;
        std::optional<juce::uint32> colour;           ///< a colour picked for this dot; empty uses the palette by slot
        int colourSlot = -1;                          ///< the shape's palette slot; -1 uses the dot's index
        float z = 0.5f;                               ///< depth, 0..1; only seen in 3D
        std::array<float, 3> extra{0.5f, 0.5f, 0.5f}; ///< its place on Morph 4, 5 and 6
    };
    /** Dot and Cursor move something (a dot, the ring's X and Y, or with `Dot` a dot's depth); Depth is the ring's
     *  depth alone. */
    enum class Gesture { Dot, Cursor, Depth };
    /** The bars Morph4..Morph6 follow Z; a bar's hidden axis is 0 (depth) to 3 (Morph 6). */
    enum class Axis { None, X, Y, Z, Morph4, Morph5, Morph6 };
    static constexpr int kHiddenAxes = 4;
    /** How far apart the bars of Morph 4..6 stand, px. */
    static constexpr int kExtraPitch = 20;
    /** The room the bars' caption takes above the plot in 3D, px. */
    static constexpr int kCaptionHeight = 14;

    static constexpr float kStep = 0.01f;
    static constexpr float kBigStep = 0.1f;
    static constexpr int kStripThickness = 10;
    /** The modulation bar's thickness, px. */
    static constexpr float kModBarThickness = 3.0f;
    /** The room past each modulation bar where a slider's menu points, px. */
    static constexpr float kStripMenuRoom = 7.0f;
    /** From the plot's edge to the far side of a slider's menu point past its modulation bar, px. */
    static constexpr float kStripReach =
        6.0f + (float)kStripThickness + 2.0f + kModBarThickness + 2.0f + kStripMenuRoom + 1.0f;
    /** How long turning depth on or off takes, ms. */
    static constexpr double kDepthMotionMs = 160.0;

    /** One routing's modulation of a slider, as the bar shows it (all 0..1 along the slider). */
    struct StripModulation {
        float baseNorm = 0.0f;  ///< where the slider sits
        float modNorm = 0.0f;   ///< base plus the live CV
        float bandStart = 0.0f; ///< the reachable range
        float bandEnd = 0.0f;
        bool positive = true;      ///< the live CV's sign
        bool bandNegative = false; ///< the range is a pull down from rest
        bool hovered = false;      ///< a cable landing here, or the bar, is hovered
        bool operator==(const StripModulation&) const = default;
    };

    /** What the map calls its parts in names, tooltips and notices. */
    struct Words {
        juce::String map = "Morph map";
        juce::String dot = "Shape";
        juce::String cursor = "Morph cursor"; ///< the thing the X, Y and Z sliders move, as a name
        juce::String ring = "cursor";         ///< ... and inside a sentence
        juce::String axis = "Morph";          ///< "Morph X"
        juce::String addTip = "double-click empty space to add a shape that copies the current blend";
    };

    MorphMap();
    ~MorphMap() override;
    void setWords(Words words);

    // ---------- content (message thread) ----------
    /** Replaces the dots; the same shape stays selected, or the cursor when that shape is gone. With `glideMoved` (an
     *  undo or redo), a dot that moved with the count unchanged is drawn gliding from where it was, and a dot such a
     *  change brings back is selected unless `keepSelection`. */
    void setDots(std::vector<Dot> dots, bool glideMoved = false, bool keepSelection = false);
    const std::vector<Dot>& getDots() const noexcept { return dots_; }
    void setCursor(float x, float y, bool glide = false);
    /** One display-rate step of a cursor following modulation: moves and repaints it but leaves its spoken names
     *  stale until flushCursorNames() or the next setCursor. */
    void followCursor(float x, float y);
    /** Brings the cursor's and the sliders' names up to its place, if a followCursor step left them stale. */
    void flushCursorNames();
    /** Where a dot or the cursor is drawn now, in map units (trails its place while a restore glide runs). */
    juce::Point<float> getDrawnDot(int index) const;
    juce::Point<float> getDrawnCursor() const;
    /** The colour a dot is drawn in now (its resolved colour; trails it while an undo, redo or colour pick glides). */
    juce::Colour getDrawnDotColour(int index) const;
    bool isMoveGliding() const noexcept;
    void stepMoveGlideForTest(double ms);
    float getMoveAlphaForTest(bool cursor, int dot) const {
        return moveTween_.alphaFor(cursor ? kCursorKey : static_cast<KeyedPointTween::Key>(dot));
    }
    juce::Point<float> getCursor() const noexcept { return cursor_; }

    /** The notes sounding now, a small named dot each (never a stop, never under the pointer); `nowMs` is the time of
     *  this frame. True while they move, so the owner's frames go on; nothing sounding costs and repaints nothing. */
    bool syncNotes(std::span<const synth::MorphNoteDot> notes, double nowMs);
    const MorphMapNotes& getNotes() const noexcept { return *notes_; }

    // ---------- depth (message thread) ----------
    /** Turns the third direction on or off; `animate` slides the slider out of the right edge (`kDepthMotionMs`,
     *  Reduce Motion fades). Off draws exactly the flat map. */
    void set3D(bool on, bool animate = true);
    bool is3D() const noexcept { return depthOn_; }
    /** 0..1 of the slider and margin shown now. */
    float getDepthReveal() const noexcept { return reveal_; }
    /** The ring's place on hidden axis `axis`; with `glide` (an undo or redo) the bar and the dots' sizes glide. */
    void setDepth(float z, bool glide = false, int axis = 0);
    float getDepth(int axis = 0) const { return hiddenValue(-1, axis); }
    /** The bars of Morph 4..6 to show (bit 0 is Morph 4) and those among them that count; a shown one that does not is
     *  greyed with the reason. They slide in like the depth slider. */
    void setDirections(unsigned shown, unsigned active, bool animate = true);
    unsigned getShownDirections() const noexcept { return shownDirections_; }
    unsigned getActiveDirections() const noexcept { return activeDirections_; }
    /** The hidden axis of the running Depth gesture. */
    int getGestureAxis() const noexcept { return gestureAxis_; }
    /** "Bars: <shape>" or "Bars: Position": what the bars set now; empty in the flat map. */
    juce::String getBarsCaption() const;
    /** The ring's place on Morph 4..6 (axis 1..3) moved by the user. */
    std::function<void(int axis, float value)> onExtraMoved;
    /** Dot `index`'s place on Morph 4..6 (axis 1..3) moved by the user. */
    std::function<void(int index, int axis, float value)> onDotExtraMoved;
    /** The dot the depth slider sets, or -1 for the ring. */
    int depthTarget() const noexcept;
    /** The value bar `axis` shows: the target's, as drawn. */
    float getShownDepth(int axis = 0) const { return drawnHidden(depthTarget(), axis); }
    /** The size and brightness dot `index` is painted with for its depth (1 and 1 in the flat map). */
    float getDotDepthScale(int index) const;
    float getDotDepthAlpha(int index) const;
    /** The colour the depth slider is filled with: the target dot's, or the accent for the ring. */
    juce::Colour getDepthSliderColour() const;
    /** The opacity of the depth slider's modulation bar: it fades out while a dot is selected. */
    float getDepthModulationAlpha() const noexcept { return depthModAlpha_; }
    /** The ring's depth moved by the user. */
    std::function<void(float)> onDepthMoved;
    /** Dot `index`'s depth moved by the user. */
    std::function<void(int, float)> onDotDepthMoved;
    /** The wheel over the map changes depth even with nothing held (a window; a card leaves it to the canvas). */
    void setWheelChangesDepth(bool always) noexcept { wheelAlways_ = always; }
    /** Test seam: advances a running depth slide to `ms` after its start. */
    void stepDepthMotionForTest(double ms);
    /** A map with no cursor (a shape list that is not morphed) hides the cursor and its Tab stop. */
    void setCursorVisible(bool visible);
    /** -1 for none; a dot stops the cursor being the selection. Moving it only repaints; it reports nothing. */
    void setSelected(int index);
    int getSelected() const noexcept { return selected_; }
    /** The cursor (the dark main dot) is the thing the user is on: it was pressed, dragged or focused, and no dot has
     *  been chosen since. Choosing a dot clears it, and no dot is selected while it holds. Reports through
     *  onCursorSelected. */
    bool isCursorSelected() const noexcept { return cursorSelected_; }
    void selectCursor();
    /** Chooses dot `index` as a click on it does, reporting it. */
    void select(int index);
    /** Draws each dot's name beside it (the large map). */
    void setShowLabels(bool show);

    // ---------- reports (all optional) ----------
    /** Bracket every edit that moves something: a drag, one key step. */
    std::function<void(Gesture)> onGestureStart;
    std::function<void(Gesture)> onGestureEnd;
    std::function<void(float, float)> onCursorMoved;
    std::function<void(int, float, float)> onDotMoved;
    /** The second press of a double-click on empty space, in map coordinates, between onGestureStart and onGestureEnd
     *  of a Dot gesture that the press goes on with as a drag. The owner selects the new dot. */
    std::function<void(float, float)> onAddAt;
    /** The user chose this dot (click, focus). */
    std::function<void(int)> onSelect;
    /** The cursor became (true) or stopped being (false) the selection. */
    std::function<void(bool)> onCursorSelected;
    std::function<void(int)> onEditDot;
    /** The Duplicate menu item and Cmd+D on dot `index`; the owner selects the copy, which then takes the focus. */
    std::function<void(int)> onDuplicateDot;
    std::function<void(int)> onDeleteDot;
    /** Ctrl+T on dot `index`: add a dot (halfway to the next one; the owner places one after the last). Returns the new
     *  dot's index, or -1 when refused. Unset: the key is not used. */
    std::function<int(int)> onInsertAfterDot;
    /** A short message about a key that did nothing (no room for another shape); unset says nothing. */
    std::function<void(const juce::String&)> onNotice;
    std::function<void(int, const juce::String&)> onRenameDot;
    /** The colour picker of "Colour..." (and Alt+C) drags this dot's colour live: no undo step, the owner just shows
     * it. */
    std::function<void(int, juce::Colour)> onPreviewDotColour;
    /** The picker closed. `original` is the colour the dot wore before (empty: its palette colour), `chosen` the final
     *  pick, empty when the pick ended where it began. The owner puts `original` back and records ONE undo step to
     *  `chosen`, or records nothing. */
    std::function<void(int, std::optional<juce::uint32> original, std::optional<juce::uint32> chosen)>
        onCommitDotColour;
    /** Where the picker keeps its favourites; null keeps them for the one popup. */
    juce::PropertiesFile* colourFavourites = nullptr;
    /** Shows a dot menu next to `screenArea` (screen coordinates); unset opens it as a real popup there. A test
     *  replaces it to inspect the menu and the area. */
    std::function<void(juce::PopupMenu&, juce::Rectangle<int> screenArea)> showMenu;
    /** Adds the owner's own items under a separator at the end of every dot menu, and makes a right-click on empty
     *  plot space open a menu of just those; unset leaves both as they were. */
    std::function<void(juce::PopupMenu&)> extendMenu;
    /** A right-click (or Shift+F10 on a focused slider) on the slider of `axis`; `screenArea` is its landing dot, where
     *  the owner opens the slider's menu. Unset does nothing. */
    std::function<void(Axis, juce::Rectangle<int> screenArea)> onStripMenu;
    /** Whether Delete may remove a dot; unset means yes. */
    std::function<bool()> canDeleteDot;

    // ---------- geometry and cables ----------
    /** The bordered plot (the focus ring frames it). A dot or the cursor never leaves `getTravelArea()`, which sits
     *  `kDotInset` inside it, so a dot with its selected ring stays inside the border at 0 and 1. */
    juce::Rectangle<float> getPlotArea() const;
    juce::Rectangle<float> getTravelArea() const;
    /** The margin kept above and right of the plot, px (room for the focus ring); the left and the bottom take the
     *  sliders. */
    static constexpr float kPlotMargin = 6.0f;
    /** How far `getTravelArea` keeps a dot or the cursor from the plot's edge, px: the keyboard stop's focus ring
     *  (11 px out from the centre) is the widest thing drawn round one, so it stays whole inside the border. */
    static constexpr float kDotInset = 12.0f;
    /** The height at which a map `width` wide has an exactly square plot. */
    static constexpr int squareHeightFor(int width, bool depth = false, int extraBars = 0) noexcept {
        return depth ? width - kDepthInset + kCaptionHeight - extraBars * kExtraPitch : width;
    }
    /** How much wider the right margin is in 3D than in the flat map, px. */
    static constexpr int kDepthInset = 25;
    juce::Point<float> toPixels(float x, float y) const;
    juce::Point<float> toMap(juce::Point<float> pixels) const;
    juce::Point<float> getDotCentre(int index) const;
    /** The painted radius of a dot at rest, and the gap its selected ring keeps from it. */
    static constexpr float kDotRadius = 6.0f;
    static constexpr float kDotRingGap = 3.0f;
    /** The screen area a menu or the colour picker of dot `index` points at: the dot with its selected ring and a small
     *  gap, so the arrow lands beside the dot and never on it. */
    juce::Rectangle<int> dotAnchorArea(int index) const;
    /** The dot indices bottom to top, as painted: the dot touched last (press, drag, key, selection) is last. */
    std::vector<int> getStackOrder() const;
    /** The dot a press at `point` (this component's coordinates) would take, or -1: the topmost one drawn there. */
    int dotAt(juce::Point<float> point) const;
    juce::Point<float> getCursorCentre() const;
    /** The slider strip of `axis` (this component's coordinates); empty for Axis::None. */
    juce::Rectangle<float> getStripBounds(Axis axis) const;
    /** The slider under `point` (this component's coordinates), for a press. */
    Axis stripAt(juce::Point<float> point) const;
    /** Where the slider of `axis`'s menu points: past its modulation bar, at its middle, clear of both. */
    juce::Point<float> stripAnchor(Axis axis) const;
    /** The strip beside the slider of `axis` the modulation bar is drawn in, spanning the whole slider. */
    juce::Rectangle<float> getModBarTrack(Axis axis) const;
    /** The bar from `fromNorm` to `toNorm` (0..1 along the slider) inside `getModBarTrack`. */
    juce::Rectangle<float> getModBarBetween(Axis axis, float fromNorm, float toNorm) const;
    /** The user's bindings for the region cycle keys, which walk the stops; none (or a null answer) means Tab and
     *  Shift+Tab. */
    void setShortcuts(std::function<const ShortcutManager*()> shortcuts) { shortcuts_ = std::move(shortcuts); }
    /** The stops Tab walks now, in order: the dots, then the cursor and the sliders while they show. */
    std::vector<juce::Component*> getWalkStops() const;
    /** Where the last Tab step asked focus to go (null: nowhere yet). Focus calls do nothing without a native window,
     *  so a test reads this. */
    juce::Component* getLastWalkTargetForTest() const noexcept { return lastWalkTarget_; }
    /** Whether the dot menu offers Edit; on by default. */
    void setEditItemShown(bool shown) noexcept { editItemShown_ = shown; }
    /** The modulation each routing on the slider of `axis` brings; empty for none. Repaints only on change. */
    void setStripModulation(Axis axis, std::vector<StripModulation> modulation);
    const std::vector<StripModulation>& getStripModulation(Axis axis) const;

    // ---------- arrow hold ----------
    /** What the arrow hold reads from the outside world; a test replaces it to supply a clock and the keys. */
    using GlideHost = KeyGlideHost;
    void setGlideHostForTest(GlideHost host);
    /** True while an arrow is held on a stop (frames are requested only then). */
    bool isGliding() const noexcept { return glide_.isHeld(); }
    /** One hold frame: the frame pump calls it each VBlank, a test calls it with its own clock. */
    void glideTickForTest() { glideTick(); }

    // ---------- motion ----------
    /** The scale and opacity dot `index` is painted with now (1 and 1 at rest). */
    float getDotScale(int index) const;
    float getDotAlpha(int index) const;
    /** Dots that have been removed and are still shrinking away. */
    int getNumLeavingDots() const noexcept;
    /** True while a grow or shrink runs (frames are requested only then). */
    bool isMoving() const noexcept;
    /** Test seam: lets an off-screen map animate, and steps a running motion to `ms` after its first frame. */
    static void setAnimateOffScreenForTest(bool animate);
    static bool animatesOffScreenForTest();
    void stepMotionForTest(double ms);

    // ---------- value readout ----------
    /** The box that says the value being set while a dot, the cursor or a slider is pressed or stepped by key ("0.42"
     *  for a slider, "X: 0.40, Y: 0.62" for the cursor or a dot): a `PointerChip` placed beside the map, never over
     *  it. Empty once it has gone. */
    juce::String getDragReadoutText() const;
    float getDragReadoutAlpha() const noexcept;
    /** True from the press (or key step) until the readout starts to fade out. */
    bool isDragReadoutShown() const noexcept { return readoutShown_; }
    /** Test mode reports `dragReadout` (its text, empty when none), `dragReadoutAlpha`, `dragReadoutOverMap` and
     *  `topDot` on a hidden child (id `morphMapState`), so this header does not pull in the state-source header. */
    void addReadoutStateProbe();
    /** Where the readout box is (this component's coordinates); empty before it has first shown. */
    juce::Rectangle<float> getDragReadoutBounds() const;
    /** Test seam: advances the readout's fade to `ms` after its start. */
    void stepReadoutForTest(double ms);

    // ---------- inspection ----------
    /** The text a tooltip shows with the pointer at `point`. */
    juce::String tooltipAt(juce::Point<int> point) const;
    juce::Component* getDotStop(int index) const;
    juce::Component* getCursorStop() const;
    juce::Component* getStripStop(Axis axis) const;
    bool isRenaming() const noexcept { return renameEditor_ != nullptr; }
    int getNumDots() const noexcept { return (int)dots_.size(); }

    // ---------- actions the menu and keys share ----------
    void beginRename(int index);
    /** Opens dot `index`'s menu; `fromKeyboard` (Return, the menu key) makes `showMenu` see menuOpenedFromKeyboard().
     */
    void showDotMenu(int index, bool fromKeyboard = false);
    /** True while `showMenu` runs for a menu a key opened: it anchors to the dot; a pointer-opened one opens at the
     *  pointer. */
    bool menuOpenedFromKeyboard() const noexcept { return menuFromKeyboard_; }
    /** Opens the colour picker for dot `index` beside it. False when there is no such dot or no owner to record it. */
    bool showDotColour(int index);
    /** The picker showDotColour() opens, not launched; null when the dot does not exist or nothing commits it. */
    std::unique_ptr<ColourPickerPopup> buildDotColourPicker(int index);
    void showStripMenu(Axis axis);
    /** The menu of empty plot space (`extendMenu`'s items), at the pointer, or at the cursor `fromKeyboard`. */
    void showBackgroundMenu(bool fromKeyboard = false);

    // ---------- Component ----------
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMove(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    juce::String getTooltip() override;
    bool showContextMenuForKeyboardFocus() override;
    bool openColourForKeyboardFocus() override;

private:
    class Stop;
    enum class Drag { None, Dot, Cursor, Strip, Empty };

    bool cursorAt(juce::Point<float> point) const;
    void rebuildStops();
    void layoutStops();
    void refreshStopNames();
    juce::String dotName(int index) const;
    bool handleStopKey(Stop& stop, const juce::KeyPress& key);
    bool walkFrom(Stop& stop, bool forward);
    bool stepStop(Stop& stop, float dx, float dy);
    bool pressArrow(Stop& stop, int keyCode, bool shift);
    void glideTick();
    void startMoveGlide(const std::vector<Dot>& before, bool glideMoved);
    void endGlide();
    void moveGlideTarget(juce::Point<float> to);
    GlideHost makeDefaultGlideHost() const;
    juce::Point<float> stopPosition(int stopIndex) const;
    void moveDot(int index, juce::Point<float> to);
    void moveCursor(juce::Point<float> to);
    void moveToStrip(Axis axis, juce::Point<float> pixels);
    void moveDepth(float z, int axis = 0);
    bool stepDepth(float dz, int stopIndex);
    static int hiddenKey(int index, int axis) noexcept;
    float hiddenValue(int target, int axis) const;
    void storeHidden(int target, int axis, float value);
    float drawnHidden(int target, int axis) const;
    float hiddenDistance(int index) const;
    bool isAxisShown(int axis) const noexcept;
    bool isAxisActive(int axis) const noexcept;
    float extraSpan() const noexcept;
    juce::Rectangle<float> getHiddenStripBounds(int axis) const;
    juce::String targetName() const;
    void refreshHiddenStopNames();
    void paintCaption(juce::Graphics& g) const;
    void paintHiddenStrip(juce::Graphics& g, int axis) const;
    Gesture depthGesture() const noexcept { return depthTarget() >= 0 ? Gesture::Dot : Gesture::Depth; }
    void startModFade();
    void updateDepthStop();
    void paintNotes(juce::Graphics& g) const;
    /** Where a dot at `centre` has its name; empty when names are not shown. */
    juce::Rectangle<float> nameArea(const juce::String& name, juce::Point<float> centre) const;
    void paintStrips(juce::Graphics& g) const;
    void paintStripModulation(juce::Graphics& g, Axis axis) const;
    float stripReach() const;
    juce::Rectangle<int> menuAreaAt(juce::Point<float> localCentre, float reach) const;
    void endRename(bool commit);
    void takeFocus(juce::Component& target);
    void deleteDotAndRefocus(int index);
    bool insertAfterDot(int index);
    bool duplicateDotAndFocus(int index);
    void startDotMotion(const std::vector<Dot>& before);
    void motionFrame(double elapsedMs);
    void endMotion();

    /** What the readout is for: the dot `readoutDot_`, the cursor, or one slider. */
    enum class ReadoutFor { None, Dot, Cursor, StripX, StripY, StripZ };
    int readoutAxis_ = 0; ///< the hidden axis the StripZ readout is for
    /** The readout for the keyboard stop with this index (a dot, -1 the cursor, -2, -3 and -4 the sliders). */
    static ReadoutFor readoutForStop(int stopIndex) noexcept {
        return stopIndex >= 0    ? ReadoutFor::Dot
               : stopIndex == -1 ? ReadoutFor::Cursor
               : stopIndex == -2 ? ReadoutFor::StripX
               : stopIndex == -3 ? ReadoutFor::StripY
                                 : ReadoutFor::StripZ;
    }
    void showReadout(ReadoutFor what, int dot = -1);
    void hideReadout();
    void holdReadoutBriefly();
    void refreshReadoutText();
    juce::String readoutTextFor() const;
    /** Shows `readoutText_` beside the map, level with what is being set. */
    void placeReadout();

    /** A dot growing in (restored or added) or shrinking out (removed), by the dot's name. */
    struct DotMotion {
        juce::String id;
        bool leaving = false;
        float progress = 0.0f; ///< 0..1 of this dot's own duration
        Dot dot;               ///< a leaving dot's last state
        int colourIndex = 0;   ///< a leaving dot's colour slot
    };
    const DotMotion* growingMotion(int index) const;

    Words words_;
    std::vector<Dot> dots_;
    juce::Point<float> cursor_{0.5f, 0.5f};
    juce::Point<float> grabOffset_; ///< pixels from the pointer to the centre of the dot or cursor being dragged
    bool cursorVisible_ = true;
    bool cursorNamesStale_ = false;
    bool showLabels_ = false;
    bool editItemShown_ = true;
    int selected_ = -1;
    std::vector<juce::String> raised_; ///< names of the touched dots, bottom to top
    void raise(int index);
    void keepStack(const std::vector<Dot>& before);
    bool menuFromKeyboard_ = false;
    bool cursorSelected_ = false;
    bool followSelectedShape(const std::vector<Dot>& before, bool restored);
    juce::Component& selectionStop();
    std::vector<StripModulation> stripModulation_[6]; // X, Y, Z, Morph 4..6

    bool depthOn_ = false;
    bool wheelAlways_ = false;
    float reveal_ = 0.0f;
    float revealAlpha_ = 1.0f; // Reduce Motion fades the slider while the geometry lands at once
    float ringDepth_ = 0.5f;
    std::array<float, 3> ringExtra_{0.5f, 0.5f, 0.5f};
    unsigned shownDirections_ = 0;
    unsigned activeDirections_ = 0;
    std::array<float, 3> extraReveal_{};
    float extraAlpha_ = 1.0f;
    AnimationDriver extraDriver_;
    int gestureAxis_ = 0;
    float depthModAlpha_ = 1.0f;
    KeyedPointTween depthTween_{*this}; // x is the depth: dots by index, the ring by kCursorKey
    juce::VBlankAnimatorUpdater depthUpdater_{this};
    AnimationDriver revealDriver_;
    AnimationDriver modFadeDriver_;
    float wheelRemainder_ = 0.0f;
    int wheelToken_ = 0;
    bool wheelGestureOpen_ = false;
    Gesture dragGesture_ = Gesture::Cursor;
    void endWheelGesture();

    bool addDotOnPress(const juce::MouseEvent& e); // true when this press added a dot and holds it
    std::unique_ptr<DoubleClickPress> doubleClick_;
    Drag drag_ = Drag::None;
    int dragIndex_ = -1;
    Axis dragAxis_ = Axis::None;
    bool dragMoved_ = false;
    bool gestureOpen_ = false;

    std::vector<std::unique_ptr<Stop>> dotStops_;
    std::unique_ptr<Stop> cursorStop_;
    std::unique_ptr<juce::Component> readoutStateProbe_;
    std::unique_ptr<Stop> stripStops_[6]; // X, Y, Z, Morph 4..6
    std::unique_ptr<juce::TextEditor> renameEditor_;
    int renameIndex_ = -1;
    std::function<const ShortcutManager*()> shortcuts_;
    juce::Component* lastWalkTarget_ = nullptr;

    KeyedPointTween moveTween_{*this}; // dots by index, the cursor by kCursorKey
    static constexpr KeyedPointTween::Key kCursorKey = -1;
    std::unique_ptr<KeyedTween<TweenColour>> colourTween_; // dot colours by index: an undo, a redo or a picked colour
    int colourPickSeen_ = -1; // ColourPick::takeSince(): a colour picked on another map of the same shapes
    std::vector<juce::Colour> drawnDotColours() const;
    void easePickedColours(const std::vector<juce::Colour>& drawnBefore);
    void writeDotColour(int index, std::optional<juce::uint32> colour);
    juce::Colour resolvedDotColour(const Dot& dot, int index) const;

    std::unique_ptr<MorphMapNotes> notes_;
    std::vector<DotMotion> motions_;
    juce::VBlankAnimatorUpdater motionUpdater_{this};
    AnimationDriver motionDriver_;
    double motionLastMs_ = 0.0;
    bool motionReduced_ = false;

    ReadoutFor readoutFor_ = ReadoutFor::None;
    int readoutDot_ = -1;
    bool readoutShown_ = false; ///< wanted: the chip also holds the app's hover tips off
    juce::String readoutText_;
    std::unique_ptr<PointerChip> readoutChip_;
    int readoutHideToken_ = 0; ///< a pending delayed hide only acts while this is the token it was started with

    MorphMapGlide glide_;
    GlideHost glideHost_;
    std::unique_ptr<ReorderFramePump> glidePump_;
    int glideStopIndex_ = -1; // the held stop, by its Stop index
    Gesture glideKind_ = Gesture::Cursor;
    bool glideGestureOpen_ = false;
    bool glideEnding_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MorphMap)
};

} // namespace synth::ui
