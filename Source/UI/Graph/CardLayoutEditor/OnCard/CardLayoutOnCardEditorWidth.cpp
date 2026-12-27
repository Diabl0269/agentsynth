// CardLayoutOnCardEditorWidth.cpp -- the card's width in Edit Layout: the edge handle on its right edge (a drag snaps
// between the width steps, arrows step, Return resets) and the fit that moves the step with the content when an edit
// changes what a row needs. Every change is one write, so one undo step; Cancel restores the opening layout, which
// holds the opening width. docs/layout/card-width-steps.md.
#include "CardLayoutOnCardEditor.h"
#include "Modules/CardWidthSteps.h"
#include "UI/Graph/CardLayoutEditor/BuiltInCardLayoutSource.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/EdgeResizeHandle.h"
#include <cmath>

namespace synth::ui {

namespace {

constexpr int kHandleWidth = 8;
constexpr int kHandleTopRoom = 28;   // below the card's header corner
constexpr int kHandleBottomRoom = 8; // above its bottom corner
constexpr int kWidthTagGap = 6;
constexpr int kChipTopGap = 2;     // between the header's buttons and the first jack, touching neither
constexpr int kHeaderButtons = 16; // a button that starts above this is one of the card's header

juce::String columnsText(double step) {
    const auto text = juce::String(step, 1);
    return text.endsWith(".0") ? text.dropLastCharacters(2) : text;
}

juce::String stepName(double step) { return columnsText(step) + (step == 1.0 ? " card width" : " card widths"); }

} // namespace

void CardLayoutOnCardEditor::setUpWidthHandle() {
    widthHandle_ = std::make_unique<EdgeResizeHandle>(EdgeResizeHandle::Axis::Horizontal);
    widthHandle_->setKeyboardFocusable(true);
    widthHandle_->setTitle("Card width");
    widthHandle_->setTooltip("Drag to set the card width: 1, 1.5, 2 or 2.5 card widths. Left and Right step it, "
                             "Return or a double-click goes back to the automatic width");
    widthHandle_->setExplicitFocusOrder(2); // just after the bar, before the controls
    widthHandle_->onDragStarted = [this] { beginWidthDrag(); };
    widthHandle_->onDragged = [this](int deltaPx) { dragWidthBy(deltaPx); };
    widthHandle_->onDragEnded = [this] { endWidthDrag(); };
    widthHandle_->onPressReleased = [this] { endWidthDrag(); };
    widthHandle_->onKeyboardStep = [this](int direction) { stepWidth(direction); };
    widthHandle_->onResetRequested = [this] { resetWidth(); };
    addAndMakeVisible(*widthHandle_);
}

// On the card's right edge, inside it: the overlay reaches no further, and the controls keep their margin from it.
void CardLayoutOnCardEditor::placeWidthHandle() {
    if (widthHandle_ == nullptr)
        return;
    const auto area = cardArea();
    widthHandle_->setBounds(toOverlay({area.getRight() - kHandleWidth, kHandleTopRoom, kHandleWidth,
                                       std::max(0, area.getHeight() - kHandleTopRoom - kHandleBottomRoom)}));
    widthHandle_->toFront(false);
}

EdgeResizeHandle* CardLayoutOnCardEditor::getWidthHandleForTest() const { return widthHandle_.get(); }

int CardLayoutOnCardEditor::cardWidthNow() const {
    if (card_ == nullptr)
        return 0;
    return cardHeld_ ? cardRest_.getWidth() : card_->getWidth();
}

// The pointer's screen pixels are card pixels once the canvas zoom is taken off.
double CardLayoutOnCardEditor::zoomNow() const {
    const auto scale = getTransform().getScaleFactor();
    return scale > 0.01f ? (double)scale : 1.0;
}

// The least width the card may have: what its layout's content needs.
int CardLayoutOnCardEditor::contentWidthNow() const {
    return source_ != nullptr ? source_->contentWidthFor(source_->currentLayout()) : 0;
}

void CardLayoutOnCardEditor::beginWidthDrag() {
    if (closed_ || source_ == nullptr || card_ == nullptr)
        return;
    flushNudge();
    cancelDrag();
    if (finishGlide_) // every step is laid out from the card at rest
        std::exchange(finishGlide_, nullptr)();
    settleCard();
    const int width = cardWidthNow();
    widthDrag_ = {true, width, width, 0.0, width, readShape()};
    widthDrag_.step = cardwidth::snapToStep(widthDrag_.wanted, contentWidthNow());
    escapeKey_.arm(*this, [this] { cancelWidthDrag(); });
    showWidthGuide();
}

// The pointer picks a step; at each new one the card, all that is on it and the cards around it glide to where a
// release would leave them, laid out from the press each time. Nothing is written until the release.
void CardLayoutOnCardEditor::dragWidthBy(int deltaPx) {
    if (!widthDrag_.active)
        return;
    widthDrag_.wanted = widthDrag_.start + (int)std::lround((double)deltaPx / zoomNow());
    const double step = cardwidth::snapToStep(widthDrag_.wanted, contentWidthNow());
    widthDrag_.step = step;
    // Pressed and not yet pulled off its width, the card keeps it, on a step or not.
    const int width =
        widthDrag_.wanted == widthDrag_.start ? widthDrag_.start : cardwidth::widthFor(contentWidthNow(), step);
    if (width != std::exchange(widthDrag_.shownWidth, width)) {
        if (width == widthDrag_.start) {
            settleNeighbours();
            glideShapeTo(widthDrag_.press);
        } else {
            const auto shape = shapeAtWidth(width);
            showNeighboursAt({shape.card.getWidth(), shape.card.getHeight()});
            glideShapeTo(shape);
        }
    }
    showWidthGuide();
}

// The release writes what is shown, as one undo step; nothing on screen moves for it.
void CardLayoutOnCardEditor::endWidthDrag() {
    if (!widthDrag_.active)
        return;
    const auto drag = std::exchange(widthDrag_, {});
    escapeKey_.disarm();
    showWidthGuide();
    if (closed_ || source_ == nullptr)
        return;
    if (drag.shownWidth == drag.start) { // let go where it began: whatever is still gliding home gets there
        if (!finishGlide_)
            settleCardIfHome();
        return;
    }
    dropGlide();
    writeWidthStep(drag.step);
}

// Esc while the edge is held: the card and its neighbours glide back to the press and the session goes on. The rest of
// the gesture does nothing.
void CardLayoutOnCardEditor::cancelWidthDrag() {
    if (!widthDrag_.active)
        return;
    const auto drag = std::exchange(widthDrag_, {});
    escapeKey_.disarm();
    widthHandle_->cancelDrag();
    showWidthGuide();
    if (closed_ || source_ == nullptr || drag.shownWidth == drag.start)
        return;
    settleNeighbours();
    glideShapeTo(drag.press);
    announce("Card width as it was");
}

// The tag naming the step, inside the card's right edge as it is drawn and under the header's buttons; on a macro's
// card, whose jacks start right under its title strip, in the strip beside its buttons. It keeps to the
// edge while it fades out, so it never stands still beside a card that is gliding back.
void CardLayoutOnCardEditor::showWidthGuide() {
    if (widthDrag_.active)
        widthTag_.setText(stepName(widthDrag_.step));
    widthTagFade_.setShown(widthDrag_.active);
    if (!widthTag_.isVisible() || card_ == nullptr)
        return;
    const int width = widthTag_.preferredWidth();
    if (const auto end = surface()->widthTagEnd()) {
        const auto at = cardArea().getPosition() + *end;
        widthTag_.setBounds(toOverlay({std::max(cardArea().getX() + 2, at.x - width),
                                       at.y - CardLayoutDropChip::kHeight / 2, width, CardLayoutDropChip::kHeight}));
        widthTag_.toFront(false);
        return;
    }
    int top = 0;
    for (const auto* child : card_->getChildren())
        if (dynamic_cast<const juce::Button*>(child) != nullptr && child->isVisible() && child->getY() < kHeaderButtons)
            top = std::max(top, child->getBottom());
    widthTag_.setBounds(toOverlay({std::max(2, cardArea().getRight() - width - kWidthTagGap),
                                   cardArea().getY() + top + kChipTopGap, width, CardLayoutDropChip::kHeight}));
    widthTag_.toFront(false);
}

// An arrow steps to the next width in that direction (never under what the content needs, never past the widest); the
// card at an automatic width counts as the step that holds it.
void CardLayoutOnCardEditor::stepWidth(int direction) {
    if (closed_ || source_ == nullptr || card_ == nullptr)
        return;
    const int now = cardWidthNow();
    const auto layout = source_->currentLayout();
    const double from = layout.widthStep.value_or(cardwidth::smallestStepFitting(now));
    const double to = cardwidth::stepBy(from, direction, contentWidthNow());
    if (cardwidth::stepWidthPx(to) == now && layout.widthStep == to)
        return announce(stepName(to) + (direction > 0 ? ", the widest" : ", the narrowest the controls allow"));
    if (direction < 0 && cardwidth::stepWidthPx(to) > now)
        return announce(stepName(from) + ", the narrowest the controls allow");
    writeWidthStep(to);
}

// Return or a double-click: the width the controls give the card again, no step stored.
void CardLayoutOnCardEditor::resetWidth() {
    if (closed_ || source_ == nullptr)
        return;
    if (source_->currentLayout().widthStep.has_value())
        writeWidthStep(std::nullopt);
}

// One write, one undo step; the card's edge and the controls glide like any other write (writeLayout).
void CardLayoutOnCardEditor::writeWidthStep(std::optional<double> step) {
    auto layout = source_->currentLayout();
    if (layout.widthStep == step)
        return;
    layout.widthStep = step;
    fitWidthOnWrite_ = false; // this write sets the width itself
    writeLayout(layout);
    fitWidthOnWrite_ = true;
    if (!closed_)
        announce(step.has_value() ? "Card width " + stepName(*step) : "Card width automatic");
}

// Every other write fits the step to the content: when the edit changes what the card's rows need, the step follows
// it (cardwidth::stepAfterEdit); when it leaves that alone, a width the person chose stays.
CardLayout CardLayoutOnCardEditor::fitWidthStep(CardLayout layout) const {
    if (source_ == nullptr || !fitWidthOnWrite_)
        return layout;
    layout.widthStep = cardwidth::stepAfterEdit(layout.widthStep, source_->contentWidthFor(source_->currentLayout()),
                                                source_->contentWidthFor(layout));
    return layout;
}

} // namespace synth::ui
