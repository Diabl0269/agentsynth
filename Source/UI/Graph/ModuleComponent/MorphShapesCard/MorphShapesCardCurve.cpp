// MorphShapesCardCurve.cpp -- the card's curve: the LFO's large custom wave, or the small curve view of the Filter's
// Custom type. Both show and edit what the map's selection names (ShownShapeCurve); this is what surrounds the curve:
// the name line, the blend line's button, the Show Curve pill and what is refused while the blend is shown.
#include "MorphShapesCard.h"
#include "ShapeNameLine.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/IconButton.h"
#include "UI/Layout/PointEditing/PointEditorKeys.h"
#include "UI/ModuleViews/MorphMap/MorphMapPalette.h"
#include "UI/ModuleViews/ShapeEditor/ModuleShapesAdapter.h"
#include "UI/ModuleViews/ShapeEditor/ShapeDropCurve.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include "UI/ModuleViews/ShapeEditor/ShownShapeCurve.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
/** A square in the map's empty bottom-left corner, under the vertical slider and left of the horizontal one. */
constexpr int kBlendButtonSize = 24;
constexpr int kBlendButtonInset = 4;
} // namespace

void MorphShapesCard::setUpShownCurve() {
    auto& editor = host_.bigCurve != nullptr ? *host_.bigCurve : curveView_;
    curve_ = std::make_unique<ShownShapeCurve>(editor, *controller_, *adapter_);
    curve_->setDescription(host_.bigCurve != nullptr ? "Custom waveform of the LFO"
                                                     : "Frequency response curve of the filter shape");
    curve_->onShownChanged = [this] { syncShownParts(); };
    // With several shapes a double-click on empty space opens the shape editor (Shift keeps adding a point); with one
    // shape it adds a point.
    const auto opensEditor = [this](const juce::MouseEvent& e) { return !e.mods.isShiftDown() && getNumShapes() >= 2; };
    editor.takesEmptyDoubleClick = opensEditor;
    editor.onEmptyDoubleClick = [this, opensEditor](const juce::MouseEvent& e) {
        if (!opensEditor(e))
            return false;
        openEditor(shownShape());
        return true;
    };
    controller_->onSelect = [this](int) { curve_->sync(); };
    map_.onCursorSelected = [this](bool) { curve_->sync(); };

    nameLine_.setTriggeredByPopupMenuClicks(true);
    nameLine_.onClick = [this] { openShapeList(); };
    nameLine_.setUndoManager(adapter_->undoManager());
    host_.card->addChildComponent(nameLine_);

    blendLineButton_.setTitle("Show Blend Line");
    blendLineButton_.setClickingTogglesState(true);
    blendLineButton_.setWantsKeyboardFocus(true);
    blendLineButton_.onClick = [this] {
        const bool show = blendLineButton_.getToggleState();
        host_.rememberView([show](synth::CardViewState& state) { state.showBlendLine = show; });
        sync();
    };
}

void MorphShapesCard::setUpCurveView() {
    curveView_.setTitle("Filter shape curve");
    curveView_.setTooltip("Dot's shape: drag points (" + fineChordLabel() + ": finely), double-click opens editor");
    // A shape dropped on the curve replaces the curve of the shape it shows. While it shows the blend the card behind
    // it takes the drop and says why nothing is replaced.
    curveView_.dropHooks.accepts = [this](synth::shapes::ShapeKind kind) {
        return shownShape() >= 0 && acceptsShapeDrop(kind);
    };
    curveView_.dropHooks.targetName = [this] {
        const auto shapes = adapter_->getShapes();
        const int target = shownShape();
        return target >= 0 && target < (int)shapes.size() ? shapes[(size_t)target].name : juce::String();
    };
    curveView_.dropHooks.dropped = [this](const synth::shapes::LibraryShape& shape) { applyPickedShape(shape); };
    curveView_.setVisibleRangeOverride(1.0);
    curveView_.setZeroSegmentPx(0.0f);
    curveView_.setTimeLabelFormatter([](double) { return juce::String(); });
    curveView_.setAxisGuides(adapter_->getAxisGuides());
    curveView_.setFillBaselineLevel(adapter_->getReferenceLevel());
    curveView_.setVisible(false);
    host_.card->addChildComponent(curveView_);

    curveToggle_.setTitle("Show Curve");
    setButtonTooltip(curveToggle_, "Show the selected dot's shape as a small curve, or the blend");
    curveToggle_.onClick = [this] {
        const bool show = curveToggle_.getToggleState();
        host_.rememberView([show](synth::CardViewState& state) { state.showCurveView = show; });
        sync();
    };
    host_.card->addChildComponent(curveToggle_);
}

/** The remembered choice, else shown from two shapes up. */
bool MorphShapesCard::curveWanted() const {
    return module_.getCardViewState().showCurveView.value_or(getNumShapes() >= 2);
}

bool MorphShapesCard::isCurveViewShown() const {
    return host_.curveView && curveFade_.isShown() && curveView_.isVisible();
}

int MorphShapesCard::shownShape() const { return curve_->shape(); }

// The blend line needs a curve to stand behind and two shapes to blend; its button greys otherwise, keeping the choice.
void MorphShapesCard::syncBlendLine() {
    const bool several = getNumShapes() >= 2;
    const bool curveOn = !host_.curveView || curveWanted();
    const bool wanted = module_.getCardViewState().showBlendLine;
    blendLineButton_.setToggleState(wanted, juce::dontSendNotification);
    blendLineButton_.setEnabled(several && curveOn);
    setButtonTooltip(blendLineButton_, !several   ? "needs two or more shapes: add one first"
                                       : !curveOn ? "turn on Show Curve first"
                                                  : "draw what plays as a dashed line behind the curve");
    curve_->setBlendLineShown(wanted);
}

/** Everything that says or depends on what the curve shows. */
void MorphShapesCard::syncShownParts() {
    const auto shapes = adapter_->getShapes();
    const int shown = shownShape();
    const bool blend = shown < 0;
    if (!blend && shown < (int)shapes.size()) {
        const auto& shape = shapes[(size_t)shown];
        nameLine_.setShown(
            {shape.name, [this, slot = morphColourSlot(shape.colourIndex, shown), chosen = shape.colour] {
                 return morphShapeColour(synth::theme::themeOf(nameLine_).colors, slot, chosen);
             }});
    } else {
        nameLine_.setShown({"Blend", nullptr});
    }
    nameLine_.setNoteShown(!blend && curve_->isBlendLineShown() && shapes.size() > 1);
    pickButton_.setEnabled(!blend);
    setButtonTooltip(pickButton_, blend ? kClickADotFirst : actiontext::kPickShapeTip);
    if (host_.shownShapeChanged)
        host_.shownShapeChanged();
}

int MorphShapesCard::layoutNameLine(int y, int x, int width, bool apply) {
    if (!nameFade_.isAttached() || !nameLine_.isVisible())
        return y;
    const int height = nameFade_.height(ShapeNameLine::kHeight, *host_.settling);
    if (apply)
        nameLine_.setBounds(x, y, width, height);
    return y + height;
}

void MorphShapesCard::placeBlendLineButton() {
    const auto map = map_.getBounds();
    blendLineButton_.setBounds(map.getX() + kBlendButtonInset, map.getBottom() - kBlendButtonInset - kBlendButtonSize,
                               kBlendButtonSize, kBlendButtonSize);
}

/** The shapes and the blend, the shown one ticked: the map's own choice, for a card whose map is hidden. */
void MorphShapesCard::openShapeList() {
    juce::PopupMenu menu;
    juce::Component::SafePointer<juce::Component> card(host_.card);
    const auto shapes = adapter_->getShapes();
    const int shown = shownShape();
    for (int i = 0; i < (int)shapes.size(); ++i)
        menu.addItem(shapes[(size_t)i].name, true, i == shown, [this, card, i] {
            if (card != nullptr)
                map_.select(i);
        });
    menu.addSeparator();
    menu.addItem("Blend", true, shown < 0, [this, card] {
        if (card != nullptr)
            map_.selectCursor();
    });
    if (host_.showMenuAt)
        host_.showMenuAt(menu, nameLine_.getScreenBounds());
    else if (host_.showMenu)
        host_.showMenu(menu);
}

} // namespace synth::ui
