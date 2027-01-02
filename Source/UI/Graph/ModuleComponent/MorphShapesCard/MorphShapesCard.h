#pragma once

// MorphShapesCard.h -- a card's Custom section for a module whose Custom wave or response is a list of shapes on a
// morph map (the Filter's Custom type, the LFO's Custom shape): the Edit shapes and Pick shape buttons, the Show Morph
// Map (and Show Curve) pills under them, the morph map, and the curve that shows the selected shape or the blend. A
// collaborator of ModuleComponent, which hands it the few things it needs through `Host`.
#include "Modules/CardViewState.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/CardBody/CardBlockFade.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Library/SoundBrowser/ShapeDropTarget.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/ShapeWindowMap.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

class ShortcutManager;

namespace synth::ui {

class CurveEditorComponent;
class IconButton;
class ModuleShapesAdapter;
class ShapeDropCurveEditor;
class ShapeMapController;
class ShapeNameLine;
class ShownShapeCurve;

class MorphShapesCard : public ShapeDropTarget {
public:
    struct Host {
        juce::Component* card = nullptr;
        std::function<void()> relayout;
        std::function<void()> makeRoom;
        /** The shape list may have changed: the card's knobs re-read whether they count. */
        std::function<void()> shapesChanged;
        bool* settling = nullptr;
        std::function<void(juce::PopupMenu&)> showMenu;
        /** Shows a menu beside `screenArea` (the Pick shape button); unset falls back to showMenu. */
        std::function<void(juce::PopupMenu&, juce::Rectangle<int> screenArea)> showMenuAt;
        /** Opens the control menu of the parameter behind raw channel `channel` beside `screenArea`; unset shows none.
         */
        std::function<void(int channel, juce::Rectangle<int> screenArea,
                           const std::function<void(juce::PopupMenu&)>& extraItems)>
            stripMenu;
        std::function<void(const std::function<void(synth::CardViewState&)>&)> rememberView;
        juce::String mapPlace;               ///< where the map sits, for the pill's tooltip ("under Edit shapes")
        std::function<bool()> customActive;  ///< the module is on its Custom type / shape
        std::function<juce::String()> title; ///< the card's title, for the window
        /** The modulation each routing on raw channel `channel` brings (empty for none); unset shows none. */
        std::function<std::vector<MorphMap::StripModulation>(int channel)> stripModulation;
        /** Where the shape window keeps its grid and spectrum choices; unset (or null) remembers nothing. */
        std::function<juce::ApplicationProperties*()> appProperties;
        /** The user's key bindings, for the map's Tab walk; unset walks with Tab and Shift+Tab. */
        std::function<const ShortcutManager*()> shortcuts;
        /** Offers MIDI Learn on a card control bound to `param`. */
        std::function<void(juce::Component&, juce::RangedAudioParameter*)> learnable;
        bool curveView = false; ///< offers the small curve view and its pill
        /** The card's own large curve, which then shows the shapes in place of the small view, with a name line the
         *  card lays out above it (layoutNameLine). Must outlive this object's detach(). */
        CurveEditorComponent* bigCurve = nullptr;
        /** The curve went to another shape or to the blend, or the shown shape's name or colour changed. */
        std::function<void()> shownShapeChanged;
    };

    /** The card, module and adapter must outlive this (detach() first). Message thread only for every member. */
    MorphShapesCard(Host host, ModuleBase& module, std::shared_ptr<ModuleShapesAdapter> adapter, int morphXChannel,
                    int morphYChannel, int morphZChannel, int morph4Channel);
    ~MorphShapesCard() override;

    /** Re-reads the type, the shape count and the remembered choice and shows or hides the parts. */
    void sync();
    /** The card's gated tick: follows undo, the editor window, automation and the knobs. */
    void poll();
    /** Lays the parts out from `y`, `topGap` (faded with the button) above the first, and returns the y below them. */
    int layout(int y, int x, int width, bool apply, int topGap = 0);
    /** A dragged library shape is taken while the module is on its Custom type and the kinds match. */
    bool acceptsShapeDrop(synth::shapes::ShapeKind kind) const override;
    void shapeDragOver(bool over, const juce::String& name) override;
    /** A drop on the card outside its map and curve view replaces the shown shape's curve, as one undo step; refused
     *  while the blend is shown. */
    bool shapeDropped(const synth::shapes::LibraryShape& shape) override;
    /** The pointer is over the card carrying a shape it would take. */
    bool isShapeDropOver() const noexcept { return dropOver_; }
    /** Paints the full drop highlight and the label saying what the drop does, over the card's `bounds`. */
    void paintShapeDropHint(juce::Graphics& g, juce::Rectangle<float> bounds) const;
    /** Closes the editor window and drops everything that references the module. */
    void detach(bool processorAlive = true);

    /** One window per card; asking again raises it and selects the shape (-1: the cursor, so the blend). Null when a
     * test hook took the window. */
    juce::DialogWindow* openEditor(int shapeIndex);
    /** The shapes the map shows (the editor's list). */
    int getNumShapes() const;
    /** The shape the curve shows, and Pick shape, Edit shapes and a drop act on (ShapeMapController::shownShape); -1
     *  while it shows the blend. */
    int shownShape() const;
    ShownShapeCurve& getShownCurve() noexcept { return *curve_; }
    /** Why an edit of the shown curve is refused while the blend is shown. */
    static constexpr const char* kClickADotFirst = "This is the blend: click a dot first";

    /** Whether a map is square: this module's own choice when it has one, else the app-wide default. */
    static constexpr bool effectiveSquare(std::optional<bool> own, bool appDefault) noexcept {
        return own.value_or(appDefault);
    }
    /** The widest a square map grows, px: a wider card keeps the map this wide, centred. */
    static constexpr int kMaxSquareSide = 400;
    /** The map's bounds in a content area `width` wide at `y`, at its full height (the fade scales it): its whole
     *  width, or a square of at most kMaxSquareSide when `square`. */
    static juce::Rectangle<int> mapBoundsFor(int x, int y, int width, bool square, bool depth = false,
                                             int extraBars = 0);
    /** The default (not square) map's height, px. */
    static int defaultMapHeight() noexcept;
    /** The app-wide square-map default (all Filter and LFO morph maps); false before the user sets it. */
    bool appSquareDefault() const;
    /** This map is drawn square now: the module's choice, else the app default. */
    bool isSquareMap() const;
    /** Sets this module's choice, as one view-state write (undo-free, like the other card views). */
    void setSquareMap(bool square);
    /** Sets the app-wide default and clears this module's own choice, so every map without one follows it. */
    void setSquareMapForAll(bool square);

    /** The map is on the card (shown or fading in). Its sliders are cursor handles only: the Morph X / Y knobs take
     *  the cables, mod dots and their gestures. */
    bool isMapShown() const;
    /** The raw CV channel of the slider of `axis` (-1 for none). */
    int axisChannel(MorphMap::Axis axis) const noexcept;

    /** The small curve view. Present only when the Host asked for it. */
    ShapeDropCurveEditor& getCurveView() noexcept { return curveView_; }
    juce::ToggleButton& getCurveToggle() noexcept { return curveToggle_; }
    bool hasCurveView() const noexcept { return host_.curveView; }
    bool isCurveViewShown() const;
    /** The name line above the Host's large curve; shown from two shapes up. Lays it out at `y`, returns the y below.
     */
    int layoutNameLine(int y, int x, int width, bool apply);
    ShapeNameLine& getNameLine() noexcept { return nameLine_; }
    /** Opens the name line's list of shapes (what a press of it does). */
    void openShapeList();
    IconButton& getBlendLineButton() noexcept { return blendLineButton_; }

    ShapeWindowMap& getMap() noexcept { return map_; }
    juce::TextButton& getEditButton() noexcept { return editButton_; }
    juce::TextButton& getPickButton() noexcept { return pickButton_; }
    /** Puts four shapes in the map's corners (see ShapeMapController::fourCorners) and shows the map. */
    void fourCorners();
    /** Opens the shape picker beside the Pick shape button (what a press of the button does). */
    void openPicker();
    /** Applies a library shape picked from the picker: the target shape takes its curve, as one undo step. False on the
     * blend, which says why. */
    bool applyPickedShape(const synth::shapes::LibraryShape& shape);
    juce::ToggleButton& getToggle() noexcept { return toggle_; }
    /** The 3D pill: turns the map's depth on and off; greyed under two shapes while off. */
    juce::ToggleButton& get3DToggle() noexcept { return depthToggle_; }
    /** The + pill after 3D: turns on the lowest of Morph 4, 5 and 6 that is off; greyed, with the reason, while the
     *  map has too few shapes for it, and gone in 2D and with all three on. */
    juce::ToggleButton& getAddDirectionButton() noexcept { return addButton_; }
    ShapeMapController& getController() noexcept { return *controller_; }
    ModuleShapesAdapter& getAdapter() noexcept { return *adapter_; }

    /** The room requests since the last glide started, and the card height the last one asked with. */
    int roomRequestsForTest() const noexcept { return roomRequests_; }
    int roomHeightForTest() const noexcept { return roomHeight_; }
    /** Test-mode state: the room requests, and the frames and longest frame gap of the last glide. */
    void addTestState(juce::DynamicObject& into) const;

private:
    // The neighbours' room while the blocks glide, and the glide's frame figures.
    bool isGliding() const noexcept;
    void requestRoomForFinalSize();
    void askForRoom();
    void startGlideStats(double atMs) noexcept;
    void noteGlideFrame() noexcept;
    bool mapWanted() const;
    int layoutPillRow(int y, int x, int width, bool apply, bool settling);
    void replaceShapeCurve(int target, const synth::shapes::LibraryShape& shape);
    /** A library shape dropped on the map: over a dot it stamps that dot, over empty space it adds a dot there. */
    void dropOnMap(const synth::shapes::LibraryShape& shape, int dot, juce::Point<float> at);
    void openStripMenu(MorphMap::Axis axis, juce::Rectangle<int> screenArea);
    void extendMapMenu(juce::PopupMenu& menu);
    void addFourCornersItem(juce::PopupMenu& menu);
    void openEditButtonMenu(bool fromKeyboard);
    int mapFullHeight(bool settling) const;
    void pushStripModulation();
    void setUpDepthToggle();
    void syncDepthToggle();
    void setUpAddDirection();
    void syncAddDirection();
    int extraBars() const;
    // MorphShapesCardCurve.cpp
    void setUpShownCurve();
    void setUpCurveView();
    bool curveWanted() const;
    void syncBlendLine();
    void syncShownParts();
    void placeBlendLineButton();

    Host host_;
    ModuleBase& module_;
    std::shared_ptr<ModuleShapesAdapter> adapter_;
    int morphXChannel_;
    int morphYChannel_;
    int morphZChannel_;
    int morph4Channel_;
    ShapeWindowMap map_; ///< the map, which also takes a dragged library shape

    std::unique_ptr<juce::TextButton> editButtonOwned_; // a CardEditorKeyButton, made in the .cpp
    juce::TextButton& editButton_;
    juce::TextButton pickButton_{actiontext::kPickShape};
    juce::ToggleButton toggle_{"Show Morph Map"};
    juce::ToggleButton depthToggle_{"3D"};
    std::unique_ptr<juce::ButtonParameterAttachment> depthAttachment_;
    bool last3D_ = false;
    juce::ToggleButton addButton_{"+"};
    synth::CardBlockFade addFade_;
    unsigned lastDirections_ = 0;
    int lastShapeCount_ = 0; // what the card's knobs last read "enough shapes" from
    std::unique_ptr<ShapeMapController> controller_;
    synth::CardBlockFade editFade_;
    synth::CardBlockFade mapFade_;
    synth::CardBlockFade curveFade_;
    /** The extra height of a square map over the default one: fades in and out with the choice, so the card glides. */
    synth::CardBlockFade squareFade_;
    juce::Component squareAnchor_; ///< what squareFade_ fades: invisible, no size, no part of the card's look
    bool lastSquare_ = false;
    int roomRequests_ = 0;
    int roomHeight_ = 0;
    int glideFrames_ = 0;
    double glideLastFrameMs_ = 0.0;
    double glideLongestGapMs_ = 0.0;
    int lastMapWidth_ = 252; ///< the content width the map was last laid out in (the square's side follows it)
    std::unique_ptr<ShapeDropCurveEditor> curveViewOwned_;
    ShapeDropCurveEditor& curveView_;
    juce::ToggleButton curveToggle_{"Show Curve"};
    std::unique_ptr<ShownShapeCurve> curve_;
    std::unique_ptr<ShapeNameLine> nameLineOwned_;
    ShapeNameLine& nameLine_;
    synth::CardBlockFade nameFade_;
    std::unique_ptr<IconButton> blendLineButtonOwned_;
    IconButton& blendLineButton_;
    juce::Component::SafePointer<juce::DialogWindow> window_;
    int lastGeneration_ = -1;
    bool lastCustom_ = false; // the type as of the last sync
    bool dropOver_ = false;
    juce::String dropName_;
};

} // namespace synth::ui
