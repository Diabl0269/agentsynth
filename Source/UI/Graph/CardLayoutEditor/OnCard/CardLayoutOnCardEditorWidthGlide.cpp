// CardLayoutOnCardEditorWidthGlide.cpp -- the card shown at another width with nothing written: a real layout at that
// width, read and put back, then one glide of the card and everything on it from where it is drawn to there. The cards
// around it follow through NeighbourPreview, planned from where they stood at the press. Used by a drag of the card's
// edge, and for the neighbours by every drag that changes the card's size. docs/layout/card-width-steps.md.
#include "CardLayoutOnCardEditor.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/CardLayoutEditor/BuiltInCardLayoutSource.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/EdgeResizeHandle.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"

namespace synth::ui {

namespace {

constexpr double kStepMs = 160.0; // the neighbours' own glide (CardGlideAnimator) runs as long, on the same curve

} // namespace

CardLayoutOnCardEditor::CardShape CardLayoutOnCardEditor::readShape() const {
    CardShape shape;
    if (card_ == nullptr)
        return shape;
    shape.card = card_->getBounds();
    shape.cells = cells_;
    for (auto* child : card_->getChildren())
        shape.parts.push_back({child, child->getBounds(), child->isVisible()});
    return shape;
}

void CardLayoutOnCardEditor::holdCard() {
    if (card_ == nullptr)
        return;
    if (!cardHeld_) {
        cardHeld_ = true;
        cardRest_ = card_->getBounds();
    }
    surface()->setLayoutHeld(true);
}

CardLayoutOnCardEditor::CardShape CardLayoutOnCardEditor::shapeAtWidth(int width) {
    return readLaidOut([this, width] { surface()->layOutAtWidth(width); });
}

// The card laid out for real, read, and laid out again as it rests: what a release would draw, so a preview is never a
// guess. Nothing paints in between, and what is drawn now is back before it returns.
CardLayoutOnCardEditor::CardShape CardLayoutOnCardEditor::readLaidOut(const std::function<void()>& layOut,
                                                                      const std::function<void()>& undo) {
    const auto shown = readShape();
    holdCard();
    const auto rest = cardRest_;
    CardShape shape;
    {
        const juce::ScopedValueSetter<bool> measuring(measuringCard_, true);
        surface()->setLayoutHeld(false);
        layOut();
        shape = readShape();
        shape.cells = collectCells(*surface(), hasSyncLooks());
        if (undo)
            undo();
        surface()->layOutAtWidth(rest.getWidth());
        card_->setBounds(rest);
        surface()->setLayoutHeld(true);
        card_->setBounds(shown.card);
    }
    for (const auto& part : shown.parts)
        if (part.component != nullptr) {
            part.component->setBounds(part.bounds);
            part.component->setVisible(part.visible);
        }
    return shape;
}

// Everything on the card part-way between two shapes; at 1 exactly the second. A part one of them does not show (a
// line between two columns) grows out of nothing or folds away.
void CardLayoutOnCardEditor::placeShape(const CardShape& from, const CardShape& to, float t) {
    if (card_ == nullptr || surface()->getCardBody() == nullptr)
        return;
    const bool landed = t >= 1.0f;
    drawCardAt(landed ? to.card : AnimationDriver::lerpBounds(from.card, to.card, t));
    for (size_t i = 0; i < to.parts.size(); ++i) {
        const auto& part = to.parts[i];
        if (part.component == nullptr)
            continue;
        auto start = part;
        if (i < from.parts.size() && from.parts[i].component == part.component)
            start = from.parts[i];
        auto a = start.bounds;
        auto b = part.bounds;
        if (a.isEmpty() && !b.isEmpty())
            a = b.withHeight(0);
        else if (b.isEmpty() && !a.isEmpty())
            b = a.withHeight(0);
        part.component->setBounds(landed ? part.bounds : AnimationDriver::lerpBounds(a, b, t));
        part.component->setVisible(landed ? part.visible : part.visible || start.visible);
    }
    if (landed) {
        cells_ = to.cells;
        reconcileOutlines();
    } else {
        for (auto& cell : cells_)
            for (const auto& target : to.cells)
                if (target.key == cell.key) {
                    for (const auto& was : from.cells)
                        if (was.key == cell.key)
                            cell = cellBetween(was, target, t);
                    if (auto* outline = getOutlineForTest(cell.key)) {
                        outline->setCaptionText(cell.captionText);
                        outline->setWidgetInk(cell.widgetInk);
                        outline->setCell(toOverlay(cell.rect));
                    }
                }
    }
    reconcileGroupHandles();
    rememberGroupShapes(); // a release part-way glides on from here
    showWidthGuide();
    if (auto* graph = graphEditor_.getComponent())
        graph->notifyModuleContentChanged(); // the cables follow the jacks and the knobs
}

// From where everything is drawn now, so a second step part-way through the first never jumps.
void CardLayoutOnCardEditor::glideShapeTo(const CardShape& to) {
    dropGlide();
    const auto from = readShape();
    if (closing_ || closed_ || !canAnimate() || prefersReducedMotion()) {
        placeShape(from, to, 1.0f);
        settleCardIfHome();
        return;
    }
    const auto place = [this, from, to](float elapsedMs) {
        placeShape(from, to, easeOutCubic(juce::jlimit(0.0f, 1.0f, elapsedMs / (float)kStepMs)));
    };
    glideFrame_ = place;
    finishGlide_ = [this, place] {
        glidePump_.stop();
        glideFrame_ = nullptr;
        place((float)kStepMs);
        settleCardIfHome();
    };
    glidePump_.runElapsed(
        kStepMs, [place](double elapsed) { place((float)elapsed); },
        [this] {
            finishGlide_ = nullptr;
            glideFrame_ = nullptr;
            settleCardIfHome();
        });
}

// Stops the glide in flight where it is drawn; the next one starts from there.
void CardLayoutOnCardEditor::dropGlide() {
    glidePump_.stop();
    previewGlides_.clear();
    glideFrame_ = nullptr;
    finishGlide_ = nullptr;
}

// ---- The cards around it ----------------------------------------------------------------------------------

// What the write of a face nobody has written yet will make room from: the plain card it opened over.
std::optional<juce::Rectangle<int>> CardLayoutOnCardEditor::unwrittenFrom() const {
    auto* graph = graphEditor_.getComponent();
    if (graph == nullptr || card_ == nullptr || !surface()->macroId().isNotEmpty())
        return std::nullopt;
    return graph->getMacroController().facePreviewedFrom(surface()->macroId());
}

// The neighbours as releasing the card at `size` would leave them. The card is sized and put back in here, so its
// layout is held meanwhile.
void CardLayoutOnCardEditor::showNeighboursAt(juce::Point<int> size) {
    if (card_ == nullptr || !surface())
        return;
    const auto before = unwrittenFrom().value_or(cardHeld_ ? cardRest_ : card_->getBounds());
    const juce::ScopedValueSetter<bool> measuring(measuringCard_, true);
    surface()->setLayoutHeld(true);
    neighbours_.show(surface()->unitKey(), *card_, size, before);
    // Not laid out again: a drag's preview has the controls away from their places at rest.
    if (!cardHeld_)
        surface()->setLayoutHeld(false);
}

// The drag is over with nothing written: the neighbours go home, or, round a face nobody has written yet, to the room
// it is shown with.
void CardLayoutOnCardEditor::settleNeighbours() {
    if (card_ != nullptr && unwrittenFrom().has_value()) {
        const auto rest = cardHeld_ ? cardRest_ : card_->getBounds();
        showNeighboursAt({rest.getWidth(), rest.getHeight()});
    } else {
        neighbours_.sendHome();
    }
}

// Runs a write that may move the neighbours for real: they are put where the model has them first, inside the glide
// that takes each from where it is drawn to where the write puts it.
void CardLayoutOnCardEditor::writeFromHome(const std::function<void()>& write) {
    std::optional<CardGlideAnimator::Scope> scope;
    if (auto* graph = graphEditor_.getComponent(); graph != nullptr && neighbours_.isActive())
        scope.emplace(graph->getCardGlide(), /*restore=*/true);
    neighbours_.putBack();
    const juce::ScopedValueSetter<bool> writing(writing_, true);
    write();
    if (!closing_ && unwrittenFrom().has_value())
        settleNeighbours();
}

} // namespace synth::ui
