// MorphShapesCard.cpp -- a card's morph-map section: what shows when, the layout, the sliders' readout and the editor
// window.
#include "MorphShapesCard.h"
#include "Modules/Shapes/MorphShapes.h"
#include "Modules/Shapes/ShapeLibrary.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/CardEditorKeyButton.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"
#include "UI/ModuleViews/ShapeEditor/ShapeDropCurve.h"
#include "UI/ModuleViews/ShapeEditor/ShapeEditorWindow.h"
#include "UI/ModuleViews/ShapeEditor/ShapePicker.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kMapWidth = 252; // the curve view's width
constexpr const char* kSquareKey = "squareMorphMaps";
// Each entry names its scope, in the words the card layout editor uses ("This module", "All <type> modules").
constexpr const char* kSquareThisText = "Square map (this module)";
constexpr const char* kSquareAllText = "Square map (all Filter and LFO modules)";
// The dots' travel keeps its old height (118 px): that plus the room the dots keep from the border (2 x kDotInset),
// the margin above and the sliders, their bars and menu points below.
constexpr int kMapHeight = 176;
constexpr int kCurveHeight = 110;
constexpr int kPickButtonWidth = 84; // "Pick shape", beside Edit shapes
constexpr int kPickButtonGap = 4;

/** The Edit shapes button: a right-click or the context-menu key opens its menu instead of the editor. */
class EditShapesButton
    : public CardEditorKeyButton<juce::TextButton>
    , public KeyboardContextMenuProvider {
public:
    using CardEditorKeyButton<juce::TextButton>::CardEditorKeyButton;
    std::function<void(bool fromKeyboard)> onMenu;

    void mouseDown(const juce::MouseEvent& e) override {
        menuPress_ = e.mods.isPopupMenu();
        if (!menuPress_)
            CardEditorKeyButton<juce::TextButton>::mouseDown(e);
        else if (onMenu)
            onMenu(false);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        // A drag during a menu press leaves the button drawn down with no click to follow.
        if (menuPress_)
            setState(juce::Button::buttonNormal);
        else
            CardEditorKeyButton<juce::TextButton>::mouseUp(e);
    }
    bool showContextMenuForKeyboardFocus() override {
        if (onMenu)
            onMenu(true);
        return onMenu != nullptr;
    }

private:
    bool menuPress_ = false;
};

int blockHeight(const synth::CardBlockFade& block, bool settling, int full) {
    return block.isAttached() ? block.height(full, settling) : full;
}
} // namespace

MorphShapesCard::MorphShapesCard(Host host, ModuleBase& module, std::shared_ptr<ModuleShapesAdapter> adapter,
                                 int morphXChannel, int morphYChannel, int morphZChannel, int morph4Channel)
    : host_(std::move(host))
    , module_(module)
    , adapter_(std::move(adapter))
    , morphXChannel_(morphXChannel)
    , morphYChannel_(morphYChannel)
    , morphZChannel_(morphZChannel)
    , morph4Channel_(morph4Channel)
    , editButtonOwned_(std::make_unique<EditShapesButton>("Edit shapes"))
    , editButton_(*editButtonOwned_)
    , curveViewOwned_(std::make_unique<ShapeDropCurveEditor>())
    , curveView_(*curveViewOwned_) {
    lastShapeCount_ = getNumShapes();
    last3D_ = adapter_->is3D(); // what is loaded is not a change to glide from
    lastDirections_ = adapter_->directionsOn();
    controller_ = std::make_unique<ShapeMapController>(map_, *adapter_);
    controller_->onEdit = [this](int index) { openEditor(index); };
    controller_->onChanged = [this] {
        lastGeneration_ = adapter_->getGeneration();
        sync(); // the count may have crossed the map's default
    };
    // While the cursor moves, the sliders' bars and the curve view under it follow on the same display-rate frames.
    controller_->onFollowFrame = [this] {
        pushStripModulation();
        syncCurveView(false);
    };
    map_.setShortcuts(host_.shortcuts);
    map_.showMenu = [this](juce::PopupMenu& menu, juce::Rectangle<int> area) {
        if (map_.menuOpenedFromKeyboard() && host_.showMenuAt)
            host_.showMenuAt(menu, area); // a key press anchors the menu to the dot
        else
            host_.showMenu(menu); // a right-click opens it at the pointer
    };
    map_.extendMenu = [this](juce::PopupMenu& menu) { extendMapMenu(menu); };
    map_.onStripMenu = [this](MorphMap::Axis axis, juce::Rectangle<int> area) { openStripMenu(axis, area); };
    map_.setShowLabels(false);
    map_.setCursorVisible(true);
    map_.dropHooks.accepts = [this](synth::shapes::ShapeKind kind) { return acceptsShapeDrop(kind); };
    map_.dropHooks.hasRoom = [this] { return getNumShapes() < adapter_->getMaxShapes(); };
    map_.dropHooks.dropped = [this](const synth::shapes::LibraryShape& shape, int dot, juce::Point<float> at) {
        dropOnMap(shape, dot, at);
    };
    controller_->refresh();

    editButton_.setTitle("Edit shapes");
    setButtonTooltip(editButton_, "Open the shape editor window");
    editButton_.onClick = [this] { openEditor(targetShapeIndex()); };
    static_cast<EditShapesButton&>(editButton_).onMenu = [this](bool fromKeyboard) {
        openEditButtonMenu(fromKeyboard);
    };
    pickButton_.setTitle(actiontext::kPickShape);
    setButtonTooltip(pickButton_, actiontext::kPickShapeTip);
    pickButton_.onClick = [this] { openPicker(); };
    setButtonTooltip(toggle_, "Show the map of shapes and the morph cursor " + host_.mapPlace);
    toggle_.onClick = [this] {
        const bool show = toggle_.getToggleState();
        host_.rememberView([show](synth::CardViewState& state) { state.showMorphMap = show; });
        sync();
    };
    for (juce::Component* part : {static_cast<juce::Component*>(&map_), static_cast<juce::Component*>(&editButton_),
                                  static_cast<juce::Component*>(&pickButton_), static_cast<juce::Component*>(&toggle_)})
        host_.card->addChildComponent(part);
    setUpDepthToggle();
    setUpAddDirection();
    squareAnchor_.setInterceptsMouseClicks(false, false);
    squareAnchor_.setAccessible(false);
    toggle_.addChildComponent(squareAnchor_); // a child of a pill, so the card's own child list is unchanged

    auto attach = [this](synth::CardBlockFade& fade, std::vector<juce::Component*> targets) {
        fade.attach(
            std::move(targets),
            [this] { // every frame of a running fade
                noteGlideFrame();
                host_.relayout();
            },
            [this] {
                host_.relayout();
                if (!isGliding()) // blocks that leave together: the last one to land asks
                    askForRoom();
            });
    };
    if (host_.curveView) {
        setUpCurveView();
        attach(editFade_, {&editButton_, &pickButton_, &toggle_, &depthToggle_, &curveToggle_});
        attach(curveFade_, {&curveView_});
    } else {
        attach(editFade_, {&editButton_, &pickButton_, &toggle_, &depthToggle_});
    }
    attach(addFade_, {&addButton_});
    attach(mapFade_, {&map_});
    attach(squareFade_, {&squareAnchor_});
    lastGeneration_ = adapter_->getGeneration();
}

MorphShapesCard::~MorphShapesCard() { detach(); }

/** The pill is the module's `morph3d` parameter, so a press is one undo step like any card switch. */
void MorphShapesCard::setUpDepthToggle() {
    host_.card->addChildComponent(depthToggle_);
    depthToggle_.setTitle("3D");
    auto* param = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&module_, "morph3d"));
    if (param == nullptr)
        return;
    depthAttachment_ = std::make_unique<juce::ButtonParameterAttachment>(*param, depthToggle_);
    depthToggle_.onClick = [this] {
        sync();
        controller_->syncCursor(); // the map's slider starts on the same frame as the card widens
    };
    if (host_.learnable)
        host_.learnable(depthToggle_, param);
}

/** Depth has nothing to arrange under two shapes, so the pill greys there; on, it stays pressable to turn off. */
void MorphShapesCard::syncDepthToggle() {
    const bool usable = getNumShapes() >= 2 || adapter_->is3D();
    depthToggle_.setEnabled(usable);
    setButtonTooltip(depthToggle_,
                     usable ? "Give the map a third direction, Morph Z" : "3D needs two or more shapes: add one first");
}

/** Not a switch of its own: a press is one undo step on the next direction's parameter. */
void MorphShapesCard::setUpAddDirection() {
    host_.card->addChildComponent(addButton_);
    addButton_.setClickingTogglesState(false);
    addButton_.onClick = [this] {
        for (int i = 0; i < synth::morph::kExtraDirections; ++i)
            if ((adapter_->directionsOn() & (1u << i)) == 0) {
                adapter_->setDirectionOn(i, true);
                sync();
                controller_->syncCursor(); // the new bar starts growing on the same frame
                return;
            }
    };
}

/** The pill offers the lowest direction that is off, and greys with the shape count that direction needs. */
void MorphShapesCard::syncAddDirection() {
    int next = 0;
    while (next < synth::morph::kExtraDirections && (adapter_->directionsOn() & (1u << next)) != 0)
        ++next;
    if (next >= synth::morph::kExtraDirections)
        return;
    const auto name = juce::String(synth::morph::kExtraNames[next]);
    const int needed = synth::morph::shapesForExtra(next);
    const bool usable = getNumShapes() >= needed;
    addButton_.setEnabled(usable);
    addButton_.setTitle("Add " + name);
    setButtonTooltip(addButton_, usable ? "Add another direction, " + name
                                        : name + " needs " + juce::String(needed) + " shapes: add more first");
}

/** How many of Morph 4..6 the map has a bar for. */
int MorphShapesCard::extraBars() const {
    int count = 0;
    for (int i = 0; i < synth::morph::kExtraDirections; ++i)
        count += (adapter_->directionsOn() & (1u << i)) != 0 ? 1 : 0;
    return count;
}

void MorphShapesCard::detach(bool processorAlive) {
    // A removed node has already freed the parameter, so the attachment is given up, not detached.
    if (processorAlive)
        depthAttachment_.reset();
    else
        (void)depthAttachment_.release();
    if (window_ != nullptr)
        delete window_.getComponent();
    window_ = nullptr;
    editFade_.reset();
    addFade_.reset();
    mapFade_.reset();
    squareFade_.reset();
    curveFade_.reset();
}

/** The remembered choice, else shown from two shapes up (one shape has nothing to arrange). */
bool MorphShapesCard::mapWanted() const {
    const auto state = module_.getCardViewState();
    return state.showMorphMap.value_or(getNumShapes() >= 2);
}

/** In Custom the buttons and the pills are there and the map follows the choice. The Morph X / Y knobs show in every
    state, so the map coming or going changes only the card's height (one glide), never its width or its knobs. */
void MorphShapesCard::sync() {
    const bool custom = host_.customActive();
    lastCustom_ = custom;
    const bool wanted = mapWanted();
    // Removing a direction or turning 3D off moves the curve: it eases there, as it does on an undo.
    const bool directionsChanged = adapter_->is3D() != last3D_ || adapter_->directionsOn() != lastDirections_;
    last3D_ = adapter_->is3D();
    syncDepthToggle();
    lastDirections_ = adapter_->directionsOn();
    syncAddDirection();
    // Only a change of count can turn a knob on or off; re-reading on every sync would lay the card out early.
    if (const int count = getNumShapes(); count != std::exchange(lastShapeCount_, count) && host_.shapesChanged)
        host_.shapesChanged();
    toggle_.setToggleState(wanted, juce::dontSendNotification);
    const bool wasGliding = isGliding();
    const double startedAt = juce::Time::getMillisecondCounterHiRes();
    // The blocks only start (or land) their fades here: room is asked for once, below, when all of them have their new
    // state. A request between two of them would be for a size the card is not going to have.
    const std::function<void()> askLater = [] {};
    editFade_.setShown(custom, *host_.settling, host_.relayout, askLater);
    addFade_.setShown(custom && last3D_ && extraBars() < synth::morph::kExtraDirections, *host_.settling,
                      host_.relayout, askLater);
    mapFade_.setShown(custom && wanted, *host_.settling, host_.relayout, askLater);
    lastSquare_ = isSquareMap();
    squareFade_.setShown(lastSquare_, *host_.settling, host_.relayout, askLater);
    if (host_.curveView) {
        const bool curveWantedNow = curveWanted();
        curveToggle_.setToggleState(curveWantedNow, juce::dontSendNotification);
        curveFade_.setShown(custom && curveWantedNow, *host_.settling, host_.relayout, askLater);
        syncCurveView(true, directionsChanged);
    }
    if (directionsChanged && host_.directionsChanged)
        host_.directionsChanged();
    if (!wasGliding && isGliding())
        startGlideStats(startedAt);
    requestRoomForFinalSize();
}

void MorphShapesCard::poll() {
    // The type (combo, automation, undo, a preset) is read here rather than from the parameter callback, which may
    // arrive on the audio thread.
    if (const bool custom = host_.customActive(); custom != lastCustom_) {
        lastCustom_ = custom;
        sync();
    }
    if (isSquareMap() != lastSquare_) // another card's "Square map for all"
        sync();
    if (adapter_->is3D() != last3D_) { // undo, a preset or automation flipped the switch
        sync();
        host_.relayout();
    }
    if (adapter_->directionsOn() != lastDirections_) { // undo, a preset or the other window
        sync();
        host_.relayout();
    }
    if (const int generation = adapter_->getGeneration(); generation != lastGeneration_) {
        lastGeneration_ = generation;
        controller_->refresh();
        sync();
    }
    pushStripModulation();
    controller_->pollCursor();
    syncCurveView(false);
}

// Top to bottom: the Edit shapes / Pick shape row, the pills under it, the map, then the curve view. The buttons and
// the pills fade with the section (editFade_); the map and the curve each fade on their own, their heights following
// the fade like the card's other panels, so whatever sits under them slides.
int MorphShapesCard::layout(int y, int x, int width, bool apply, int topGap) {
    if (!editButton_.isVisible())
        return y;
    const bool settling = *host_.settling;
    y += blockHeight(editFade_, settling, topGap);
    if (apply) {
        const int w = juce::jmin(width, synth::cardbody::kNarrowContentWidth);
        const int h = blockHeight(editFade_, settling, synth::cardbody::kRowHeight);
        const int left = x + (width - w) / 2;
        const int pickW = juce::jmin(kPickButtonWidth, w / 2);
        editButton_.setBounds(left, y, w - pickW - kPickButtonGap, h);
        pickButton_.setBounds(left + w - pickW, y, pickW, h);
    }
    y += blockHeight(editFade_, settling, synth::cardbody::kRowHeight + synth::cardbody::kBlockGap);
    y = layoutPillRow(y, x, width, apply, settling);
    lastMapWidth_ = width;
    if (mapFade_.isAttached() && map_.isVisible()) {
        if (apply) {
            auto bounds = mapBoundsFor(x, y, width, isSquareMap(), adapter_->is3D(), extraBars());
            map_.setBounds(bounds.withHeight(blockHeight(mapFade_, settling, mapFullHeight(settling))));
        }
        y += blockHeight(mapFade_, settling, mapFullHeight(settling) + synth::cardbody::kBlockGap);
    }
    if (host_.curveView && curveFade_.isAttached() && curveView_.isVisible()) {
        if (apply) {
            const int w = juce::jmin(width, kMapWidth);
            curveView_.setBounds(x + (width - w) / 2, y, w, blockHeight(curveFade_, settling, kCurveHeight));
        }
        y += blockHeight(curveFade_, settling, kCurveHeight + synth::cardbody::kBlockGap);
    }
    return y;
}

// The Show Morph Map pill (and Show Curve beside it) as one centred row under the buttons, in the footer's pill size.
int MorphShapesCard::layoutPillRow(int y, int x, int width, bool apply, bool settling) {
    using Theme = synth::theme::AppLookAndFeel;
    const int rowHeight = blockHeight(editFade_, settling, synth::cardbody::kRowHeight);
    if (apply) {
        const int mapW = Theme::togglePillWidth(toggle_.getButtonText());
        const int depthW = Theme::togglePillWidth(depthToggle_.getButtonText());
        const int curveW = host_.curveView ? Theme::togglePillWidth(curveToggle_.getButtonText()) : 0;
        const bool add = addFade_.isAttached() && addButton_.isVisible();
        const int addW = add ? Theme::togglePillWidth(addButton_.getButtonText()) : 0;
        const int addSpan = add ? synth::cardbody::kFooterGap + addW : 0;
        const int total = mapW + synth::cardbody::kFooterGap + depthW + addSpan +
                          (host_.curveView ? synth::cardbody::kFooterGap + curveW : 0);
        const int left = x + (width - total) / 2;
        const int pillH = juce::jmin(rowHeight, Theme::kTogglePillHeight);
        const int pillY = y + (rowHeight - pillH) / 2;
        toggle_.setBounds(left, pillY, mapW, pillH);
        const int depthX = left + mapW + synth::cardbody::kFooterGap;
        depthToggle_.setBounds(depthX, pillY, depthW, pillH);
        if (add)
            addButton_.setBounds(depthX + depthW + synth::cardbody::kFooterGap, pillY, addW, pillH);
        if (host_.curveView)
            curveToggle_.setBounds(depthX + depthW + addSpan + synth::cardbody::kFooterGap, pillY, curveW, pillH);
    }
    return y + blockHeight(editFade_, settling, synth::cardbody::kRowHeight + synth::cardbody::kBlockGap);
}

/** One window per card; asking again selects the shape in the open one. The adapter's title follows a rename. */
juce::DialogWindow* MorphShapesCard::openEditor(int shapeIndex) {
    if (window_ != nullptr && !window_->isVisible())
        delete window_.getComponent(); // closed, and only waiting for its own deletion
    if (window_ != nullptr) {
        focusShapeEditorWindow(*window_);
        if (auto* editor = dynamic_cast<ShapeListEditor*>(window_->getContentComponent()))
            editor->setSelected(shapeIndex);
        return window_.getComponent();
    }
    adapter_->setModuleName(host_.title());
    adapter_->setApplicationProperties(host_.appProperties ? host_.appProperties() : nullptr);
    window_ =
        openShapeEditorWindow(adapter_, shapeIndex, host_.card,
                              [this](MorphMap::Axis axis, juce::Rectangle<int> area) { openStripMenu(axis, area); });
    return window_.getComponent();
}

/** A right-click on a slider of the card's map or of the window's: the owner's control menu for that slider's
    parameter, at `screenArea`. */
void MorphShapesCard::openStripMenu(MorphMap::Axis axis, juce::Rectangle<int> screenArea) {
    if (!host_.stripMenu)
        return;
    std::function<void(juce::PopupMenu&)> extraItems;
    if (axis >= MorphMap::Axis::Morph4) {
        const int direction = (int)axis - (int)MorphMap::Axis::Morph4;
        extraItems = [this, alive = juce::Component::SafePointer<juce::Component>(host_.card),
                      direction](juce::PopupMenu& menu) {
            menu.addItem("Remove this direction", [this, alive, direction] {
                if (alive == nullptr)
                    return;
                adapter_->setDirectionOn(direction, false);
                sync();
                controller_->syncCursor();
            });
        };
    }
    host_.stripMenu(axisChannel(axis), screenArea, extraItems);
}

int MorphShapesCard::getNumShapes() const { return (int)adapter_->getShapes().size(); }

int MorphShapesCard::nearestShapeToCursor() const {
    const auto cursor = adapter_->getCursor();
    synth::morph::ExtraCursor extra;
    extra.mask = synth::morph::effectiveMask(adapter_->directionsOn(), getNumShapes());
    for (int i = 0; i < synth::morph::kExtraDirections; ++i)
        extra.value[(size_t)i] = adapter_->getCursorDepth(i + 1);
    return synth::morph::nearestShapeIndex(adapter_->getShapes(), cursor.x, cursor.y,
                                           adapter_->is3D() ? std::optional(adapter_->getCursorDepth()) : std::nullopt,
                                           extra);
}

/** What Pick shape and Edit shapes act on: the dot the user selected on the map, else the one nearest the cursor.
    The cursor being the selection has no dot to act on, so it falls to the nearest one too. */
int MorphShapesCard::targetShapeIndex() const {
    const int selected = map_.getSelected();
    if (!map_.isCursorSelected() && selected >= 0 && selected < getNumShapes())
        return selected;
    return nearestShapeToCursor();
}

// ---------------------------------------------------------------------------------------------------------------
// Sliders
// ---------------------------------------------------------------------------------------------------------------

bool MorphShapesCard::isMapShown() const { return mapFade_.isShown() && map_.isVisible(); }

int MorphShapesCard::axisChannel(MorphMap::Axis axis) const noexcept {
    switch (axis) {
    case MorphMap::Axis::X:
        return morphXChannel_;
    case MorphMap::Axis::Y:
        return morphYChannel_;
    case MorphMap::Axis::Z:
        return morphZChannel_;
    case MorphMap::Axis::Morph4:
    case MorphMap::Axis::Morph5:
    case MorphMap::Axis::Morph6:
        return morph4Channel_ + (int)axis - (int)MorphMap::Axis::Morph4;
    case MorphMap::Axis::None:
        break;
    }
    return -1;
}

// ---------------------------------------------------------------------------------------------------------------
// Modulation
// ---------------------------------------------------------------------------------------------------------------

/** The sliders' bars read the knobs' modulation (read-only: the knobs own the cables and their gestures). The reading
    is taken on the card's gated tick; the map repaints only when a bar actually changed. */
void MorphShapesCard::pushStripModulation() {
    const bool live = host_.stripModulation && isMapShown();
    map_.setStripModulation(MorphMap::Axis::X,
                            live ? host_.stripModulation(morphXChannel_) : std::vector<MorphMap::StripModulation>{});
    map_.setStripModulation(MorphMap::Axis::Y,
                            live ? host_.stripModulation(morphYChannel_) : std::vector<MorphMap::StripModulation>{});
    map_.setStripModulation(MorphMap::Axis::Z, live && adapter_->is3D() ? host_.stripModulation(morphZChannel_)
                                                                        : std::vector<MorphMap::StripModulation>{});
    for (const auto axis : {MorphMap::Axis::Morph4, MorphMap::Axis::Morph5, MorphMap::Axis::Morph6}) {
        const bool on = (adapter_->directionsOn() & (1u << ((int)axis - (int)MorphMap::Axis::Morph4))) != 0;
        map_.setStripModulation(axis, live && on ? host_.stripModulation(axisChannel(axis))
                                                 : std::vector<MorphMap::StripModulation>{});
    }
}

bool MorphShapesCard::acceptsShapeDrop(synth::shapes::ShapeKind kind) const {
    return host_.customActive && host_.customActive() &&
           synth::shapes::kindFromWord(adapter_->getPreferenceKind()) == kind;
}

void MorphShapesCard::shapeDragOver(bool over, const juce::String& name) {
    dropOver_ = over;
    dropName_ = over ? name : juce::String();
    if (host_.card != nullptr)
        host_.card->repaint();
}

// The shape under the cursor is the one the card's curve editor shows, so that is the one a drop replaces.
void MorphShapesCard::shapeDropped(const synth::shapes::LibraryShape& shape) {
    replaceShapeCurve(nearestShapeToCursor(), shape);
}

// A drop on the map follows the shape window's map: over a dot it stamps that dot, over empty space it adds a dot there
// (named for the shape, selected), each one undo step.
void MorphShapesCard::dropOnMap(const synth::shapes::LibraryShape& shape, int dot, juce::Point<float> at) {
    if (!acceptsShapeDrop(shape.kind))
        return;
    if (dot >= 0) {
        replaceShapeCurve(dot, shape);
        return;
    }
    controller_->addShapeAt(at.x, at.y, [&shape](ShapeItem& item) {
        item.curve = shape.curve;
        item.name = shape.name;
    });
    if (host_.card != nullptr)
        host_.card->repaint();
}

void MorphShapesCard::applyPickedShape(const synth::shapes::LibraryShape& shape) {
    replaceShapeCurve(targetShapeIndex(), shape);
}

void MorphShapesCard::replaceShapeCurve(int target, const synth::shapes::LibraryShape& shape) {
    auto shapes = adapter_->getShapes();
    if (shapes.empty() || !acceptsShapeDrop(shape.kind))
        return;
    const auto index = (size_t)juce::jlimit(0, (int)shapes.size() - 1, target);
    adapter_->beginEdit();
    shapes[index].curve = shape.curve;
    adapter_->setShapes(shapes);
    adapter_->endEdit();
    if (host_.card != nullptr)
        host_.card->repaint();
}

// The library shapes of this module's kind, each with its picture and badge. A pick is one undo step and counts as a
// use, like a drop, so Used recently lists it.
void MorphShapesCard::openPicker() {
    const auto kind = synth::shapes::kindFromWord(adapter_->getPreferenceKind());
    if (!kind.has_value() || !(host_.customActive && host_.customActive()))
        return;
    juce::Component::SafePointer<juce::Component> card(host_.card);
    auto menu = makeShapePickerMenu(libraryPickerEntries(synth::shapes::ShapeLibrary::shared(), *kind),
                                    [this, card](const ShapePickerEntry& entry) {
                                        if (card == nullptr || !entry.libraryShape.has_value())
                                            return;
                                        applyPickedShape(*entry.libraryShape);
                                        synth::shapes::ShapeLibrary::shared().noteUsed(*entry.libraryShape);
                                    });
    if (host_.showMenuAt)
        host_.showMenuAt(menu, pickButton_.getScreenBounds());
    else if (host_.showMenu)
        host_.showMenu(menu);
}

void MorphShapesCard::paintShapeDropHint(juce::Graphics& g, juce::Rectangle<float> bounds) const {
    const auto& theme = synth::theme::themeOf(*host_.card);
    g.setColour(theme.colors.accent.withAlpha(0.12f));
    g.fillRoundedRectangle(bounds, theme.metrics.cornerRadius);
    g.setColour(theme.colors.accent);
    g.drawRoundedRectangle(bounds.reduced(1.0f), theme.metrics.cornerRadius, theme.metrics.borderWidth * 2.0f);
    const juce::Font font{juce::FontOptions(13.0f)};
    const auto label = "Stamp " + dropName_ + " here";
    const float width =
        juce::jmin(bounds.getWidth() - 16.0f, juce::GlyphArrangement::getStringWidth(font, label) + 20.0f);
    const auto pill = juce::Rectangle<float>(width, 24.0f).withCentre(bounds.getCentre());
    g.setColour(theme.colors.surfaceHi.withAlpha(0.95f));
    g.fillRoundedRectangle(pill, theme.metrics.cornerRadiusSmall);
    g.setColour(theme.colors.textPrimary);
    g.setFont(font);
    g.drawText(label, pill.reduced(8.0f, 0.0f), juce::Justification::centred, true);
}

// ---------------------------------------------------------------------------------------------------------------
// Room for the neighbours while the blocks glide (docs/layout/animation.md#fading-things-in-and-out)
// ---------------------------------------------------------------------------------------------------------------

bool MorphShapesCard::isGliding() const noexcept {
    return editFade_.isFading() || addFade_.isFading() || mapFade_.isFading() || squareFade_.isFading() ||
           curveFade_.isFading();
}

/** One request per change, measured with every block at the size it ends at, so a neighbour moves once. A change that
    only shrinks the card asks nothing here: the room goes back when the fade has ended (the fades' hidden callback). */
void MorphShapesCard::requestRoomForFinalSize() {
    bool growing = false;
    bool shrinking = false;
    for (const auto* fade : {&editFade_, &addFade_, &mapFade_, &squareFade_, &curveFade_})
        if (fade->isFading())
            (fade->isShown() ? growing : shrinking) = true;
    if (shrinking && !growing)
        return;
    *host_.settling = true;
    host_.relayout();
    askForRoom();
    *host_.settling = false;
    host_.relayout();
}

void MorphShapesCard::askForRoom() {
    ++roomRequests_;
    roomHeight_ = host_.card->getHeight();
    host_.makeRoom();
}

void MorphShapesCard::startGlideStats(double atMs) noexcept {
    roomRequests_ = 0;
    glideFrames_ = 0;
    glideLongestGapMs_ = 0.0;
    glideLastFrameMs_ = atMs;
}

// Blocks that glide together each report the same display frame, so calls within a millisecond are one frame.
void MorphShapesCard::noteGlideFrame() noexcept {
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (now - glideLastFrameMs_ < 1.0)
        return;
    glideLongestGapMs_ = juce::jmax(glideLongestGapMs_, now - glideLastFrameMs_);
    glideLastFrameMs_ = now;
    ++glideFrames_;
}

void MorphShapesCard::addTestState(juce::DynamicObject& into) const {
    into.setProperty("morphRoomRequests", roomRequests_);
    into.setProperty("morphRoomHeight", roomHeight_);
    into.setProperty("morphGlideFrames", glideFrames_);
    into.setProperty("morphGlideLongestGapMs", juce::roundToInt(glideLongestGapMs_));
}

int MorphShapesCard::defaultMapHeight() noexcept { return kMapHeight; }

juce::Rectangle<int> MorphShapesCard::mapBoundsFor(int x, int y, int width, bool square, bool depth, int extraBars) {
    if (!square)
        return {x, y, width, kMapHeight};
    const int side = juce::jmin(width, kMaxSquareSide);
    return {x + (width - side) / 2, y, side, MorphMap::squareHeightFor(side, depth, extraBars)};
}

bool MorphShapesCard::appSquareDefault() const {
    auto* properties = host_.appProperties ? host_.appProperties() : nullptr;
    return properties != nullptr && properties->getUserSettings() != nullptr &&
           properties->getUserSettings()->getBoolValue(kSquareKey, false);
}

bool MorphShapesCard::isSquareMap() const {
    return effectiveSquare(module_.getCardViewState().squareMap, appSquareDefault());
}

void MorphShapesCard::setSquareMap(bool square) {
    host_.rememberView([square](synth::CardViewState& state) { state.squareMap = square; });
    sync();
}

void MorphShapesCard::setSquareMapForAll(bool square) {
    if (auto* properties = host_.appProperties ? host_.appProperties() : nullptr;
        properties != nullptr && properties->getUserSettings() != nullptr) {
        properties->getUserSettings()->setValue(kSquareKey, square ? "1" : "0");
        properties->getUserSettings()->saveIfNeeded();
    }
    host_.rememberView([](synth::CardViewState& state) { state.squareMap.reset(); });
    sync();
}

/** The map's own right-click items, after the dot items (and alone on empty space): this module's choice, then the
    app-wide default, each saying its scope. The second turns the default on, or off when it is already on and this
    module follows it. */
void MorphShapesCard::extendMapMenu(juce::PopupMenu& menu) {
    juce::Component::SafePointer<juce::Component> alive(host_.card);
    const bool square = isSquareMap();
    const bool appSquare = appSquareDefault();
    const bool following = !module_.getCardViewState().squareMap.has_value();
    addFourCornersItem(menu);
    menu.addItem(kSquareThisText, true, square, [this, alive, square] {
        if (alive != nullptr)
            setSquareMap(!square);
    });
    const bool allOn = appSquare && following;
    menu.addItem(kSquareAllText, true, allOn, [this, alive, allOn] {
        if (alive != nullptr)
            setSquareMapForAll(!allOn);
    });
}

void MorphShapesCard::addFourCornersItem(juce::PopupMenu& menu) {
    juce::Component::SafePointer<juce::Component> alive(host_.card);
    menu.addItem(ShapeMapController::kFourCornersText, [this, alive] {
        if (alive != nullptr)
            fourCorners();
    });
}

void MorphShapesCard::openEditButtonMenu(bool fromKeyboard) {
    juce::PopupMenu menu;
    addFourCornersItem(menu);
    if (fromKeyboard && host_.showMenuAt)
        host_.showMenuAt(menu, editButton_.getScreenBounds());
    else if (host_.showMenu)
        host_.showMenu(menu);
}

/** The map is turned on only when the user had hidden it: with four shapes it shows by itself. */
void MorphShapesCard::fourCorners() {
    if (module_.getCardViewState().showMorphMap == false)
        host_.rememberView([](synth::CardViewState& state) { state.showMorphMap = true; });
    controller_->fourCorners();
    if (host_.card != nullptr)
        host_.card->repaint();
}

/** The map's full height now: the default plus the square's extra, which fades in with the choice. */
int MorphShapesCard::mapFullHeight(bool settling) const {
    const int extra =
        MorphMap::squareHeightFor(juce::jmin(lastMapWidth_, kMaxSquareSide), adapter_->is3D(), extraBars()) -
        kMapHeight;
    return kMapHeight + squareFade_.height(extra, settling);
}

} // namespace synth::ui
