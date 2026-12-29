// CardLayoutOnCardEditor.cpp -- the on-card layout editor's session: opening over a card, keeping one
// outline per control in step with the card the source rebuilds, and ending with Done or Cancel.
// docs/layout/module-card-layout.md#editing-a-layout.
#include "CardLayoutOnCardEditor.h"
#include "AppUndoManager.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardItemKey.h"
#include "UI/Graph/CardLayoutEditor/BuiltInCardLayoutSource.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/EdgeResizeHandle.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <utility>

namespace synth::ui {

namespace {

constexpr double kGrowInMs = 230.0;
constexpr double kGrowOutMs = 170.0;
constexpr double kReducedFadeMs = 80.0;
constexpr int kBarMargin = 8;
constexpr int kAddGap = 4;

// The overlay is the card, the room above it for the edit bar and the strip under it for "+ Add control".
juce::Rectangle<int> overlayBoundsFor(juce::Rectangle<int> card) {
    return card.withTop(card.getY() - CardLayoutOnCardEditor::kTabRoom)
        .withBottom(card.getBottom() + CardLayoutOnCardEditor::kAddStripHeight);
}

// Cards crowding the one about to be edited are cleared as the session opens, outside any undo record: left to the
// reflow of a write, the move would join that write's step and undoing the change would put them back under the card.
// A zero noted size makes the reflow count all of the card's footprint, not only what it has grown over since.
void clearCrowding(GraphEditor& editor, ModuleComponent& card) {
    editor.getMacroController().noteModuleSize(card.getNodeId(), {});
    editor.handleModuleResized(&card);
}

} // namespace

CardLayoutOnCardEditor::CardLayoutOnCardEditor(GraphEditor& editor, std::unique_ptr<OnCardLayoutSource> source,
                                               const ShortcutManager* shortcuts)
    : graphEditor_(&editor)
    , shortcuts_(shortcuts)
    , source_(std::move(source))
    , neighbours_(editor) {
    setTitle("Layout editing");
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    editBar_.onCancel = [this] { cancel(); };
    editBar_.onDone = [this] { done(); };
    editBar_.onArrange = [this](FaceArrangement wanted) { arrangeAs(wanted); };
    editBar_.onHeader = [this] { openHeaderPanel(); };
    editBar_.onPreset = [this] {
        buildPresetMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(editBar_.getPresetButton()));
    };
    editBar_.onApplyTo = [this] {
        buildApplyToMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(editBar_.getApplyToButton()));
    };
    editBar_.setExplicitFocusOrder(1); // the bar's buttons are the first Tab stops
    editTab_.setExplicitFocusOrder(1);
    editBar_.setScopeButtonsShown(source_->offersScopes());
    addAndMakeVisible(editTab_);
    addControl_.setTitle("Add control");
    addControl_.setTooltip(source_->offersScopes() ? "Add a hidden control" : "Add a control to the face");
    addControl_.onClick = [this] { openAddPanel(); };
    addAndMakeVisible(addControl_);
    timeTempo_.setTooltip("Shared: one set of controls for the Time and Tempo looks. Separate: each look has its "
                          "own controls and positions");
    timeTempo_.onChange = [this](int index) { chooseTimeTempo(index); };
    timeTempo_.setVisible(false);
    timeTempoFade_.onFrame = [this] { resized(); };
    addChildComponent(timeTempo_);
    hideZone_.setVisible(false);
    addChildComponent(hideZone_);
    renameLabel_.setComponentID("layoutGroupRename");
    renameLabel_.setEditable(false, false, false); // opened by showEditor() from a handle, never by a click
    renameLabel_.setJustificationType(juce::Justification::centredLeft);
    renameLabel_.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    renameLabel_.setWantsKeyboardFocus(false);
    renameLabel_.setTitle("Group name");
    renameLabel_.onEditorHide = [this] { renameLabel_.setVisible(false); };
    renameLabel_.onTextChange = [this] { commitRename(renameLabel_.getText()); };
    addChildComponent(renameLabel_);
    addChildComponent(dropChip_);
    widthTag_.setComponentID("cardWidthTag");
    addChildComponent(widthTag_);
    setUpWidthHandle();
}

// Ending the session without Done or Cancel (the owner let go of it) keeps the layout, as Done does.
CardLayoutOnCardEditor::~CardLayoutOnCardEditor() {
    stopTimer();
    cancelPendingUpdate();
    closePanel();
    neighbours_.putBack();
    if (!closed_) { // a closed session already let go; another may hold the card and the mini map by now
        releaseCardGlide();
        updateMinimapRoom(false);
    }
    if (canvas_ != nullptr)
        canvas_->removeComponentListener(this);
    if (card_ != nullptr)
        card_->removeComponentListener(this);
    source_.reset();
}

// The canvas slides every card its restore resized, as a snapshot drawn over the card. The editor animates its own
// card, so it is left out of that slide while the session lasts.
void CardLayoutOnCardEditor::releaseCardGlide() {
    if (auto* graph = graphEditor_.getComponent(); graph != nullptr && source_ != nullptr)
        graph->getCardGlide().setCardExempt(source_->glideKey(), false);
}

std::unique_ptr<CardLayoutOnCardEditor> CardLayoutOnCardEditor::open(GraphEditor& editor, ::AppUndoManager* undo,
                                                                     juce::AudioProcessorGraph::NodeID nodeId,
                                                                     const ShortcutManager* shortcuts) {
    for (auto* comp : editor.getModuleComponents()) {
        if (comp == nullptr || comp->getNodeId() != nodeId)
            continue;
        const auto* body = comp->getCardBody();
        if (body == nullptr || !body->drawsFromLayout() || comp->getParentComponent() == nullptr)
            return nullptr;
        auto opened =
            openOver(editor, undo, std::make_unique<BuiltInCardLayoutSource>(editor, undo, nodeId), shortcuts);
        if (opened != nullptr)
            clearCrowding(editor, *comp);
        return opened;
    }
    return nullptr;
}

std::unique_ptr<CardLayoutOnCardEditor> CardLayoutOnCardEditor::openOver(GraphEditor& editor, ::AppUndoManager* undo,
                                                                         std::unique_ptr<OnCardLayoutSource> source,
                                                                         const ShortcutManager* shortcuts) {
    auto* card = source != nullptr ? source->findCard() : nullptr;
    const OnCardSurface surface(card);
    if (!surface || surface.getCardBody() == nullptr || card->getParentComponent() == nullptr)
        return nullptr;
    const auto glideKey = source->glideKey();
    std::unique_ptr<CardLayoutOnCardEditor> opened(new CardLayoutOnCardEditor(editor, std::move(source), shortcuts));
    opened->attachTo(*card);
    editor.getCardGlide().setCardExempt(glideKey, true);
    // An undo or redo rebuilds the card; the editor re-syncs to it before the restore returns, so no frame shows
    // the restored layout under outlines still at the old one.
    if (undo != nullptr)
        opened->restoreHook_ = undo->addRestoreSettledHook([self = opened.get()] { self->handleUpdateNowIfNeeded(); });
    opened->rememberSync();
    opened->syncToCard();
    if (opened->unwrittenFrom().has_value())
        opened->settleNeighbours();
    opened->followCard(true);
    if (opened->isShowing()) {
        opened->playEntrance();
        if (auto* first = opened->outlines_.getFirst())
            first->grabKeyboardFocus();
    }
    return opened;
}

void CardLayoutOnCardEditor::cardBodyRebuilt() {
    if (writing_ || closing_ || closed_)
        return;
    cardRebuilt_ = true;
    triggerAsyncUpdate();
}

// The overlay is a child of the GraphEditor just above the canvas, wearing the canvas's own transform, so its bounds
// are canvas coordinates; a child of the card could not outlive the rebuild every write causes, and a child of the
// canvas could neither draw nor be clicked above a card at the canvas's top wall. It follows the card's bounds and
// rejoins whichever card the node has next.
void CardLayoutOnCardEditor::attachTo(juce::Component& card) {
    if (card_ != nullptr && card_ != &card)
        card_->removeComponentListener(this);
    card_ = &card;
    cardIdentity_ = &card;
    card.addComponentListener(this);
    if (const OnCardSurface attached(&card); attached)
        attached.setBodyRebuiltCallback([self = juce::Component::SafePointer<CardLayoutOnCardEditor>(this)] {
            if (auto* editor = self.getComponent())
                editor->cardBodyRebuilt();
        });
    cardHeld_ = false;
    auto* graph = graphEditor_.getComponent();
    if (auto* canvas = card.getParentComponent(); canvas != nullptr && graph != nullptr) {
        if (canvas_ != canvas) {
            canvas_ = canvas;
            canvas->addComponentListener(this);
        }
        if (getParentComponent() != graph)
            graph->addChildComponent(this, graph->getIndexOfChildComponent(canvas) + 1);
    }
    setVisible(true);
}

void CardLayoutOnCardEditor::placeOver(juce::Rectangle<int> card) {
    if (canvas_ != nullptr)
        setTransform(canvas_->getTransform());
    setBounds(overlayBoundsFor(card));
    if (!closed_)
        updateMinimapRoom(true);
}

// The mini map gives way while it would lie over the bar; the user's own preference is not touched.
void CardLayoutOnCardEditor::updateMinimapRoom(bool wanted) {
    auto* graph = graphEditor_.getComponent();
    if (graph == nullptr)
        return;
    auto& map = graph->getMinimap();
    const auto tab = graph->getLocalArea(this, editTab_.restingBarBounds() + editTab_.getPosition());
    // Where the map rests, give or take its own slide.
    const bool giveWay = wanted && tab.intersects(map.getBounds().expanded(CardLayoutEditTab::kGlow));
    if (giveWay == (bool)map.getProperties().getWithDefault(synth::ui::kMinimapGivesWay, false))
        return;
    map.getProperties().set(synth::ui::kMinimapGivesWay, giveWay);
    graph->setMinimapVisible(graph->isMinimapVisible());
}

void CardLayoutOnCardEditor::playEntrance() {
    setAlpha(0.0f);
    editTab_.setGrow(prefersReducedMotion() ? 1.0f : popup_motion::kGrowInStartScale);
    fadeTo(1.0f);
}

// Reads the card as it is now: its bounds, one cell per outlined control, one outline per cell.
void CardLayoutOnCardEditor::syncToCard() {
    if (closed_)
        return;
    auto* card = source_->findCard();
    const OnCardSurface surface(card);
    if (!surface || surface.getCardBody() == nullptr || !source_->isAlive()) {
        close(true);
        return;
    }
    if (card != card_.getComponent())
        attachTo(*card);
    dropHideProxy();
    drag_ = {};
    groupDrag_ = {};
    groupSession_.discard();
    cancelRename();
    guides_.clear();
    refreshTimeTempo();
    refreshArrangement();
    refreshHeader();
    placeOver(card->getBounds());
    cells_ = collectCells(surface, hasSyncLooks());
    refreshHomes();
    watchTabs(*card);
    reconcileOutlines();
    reconcileGroupHandles();
    raisePlacedOutlines();
    placeWidthHandle();
    repaint();
    refreshPanel();
    refreshAddPanel();
    rememberGroupShapes();
    rememberCardImage();
}

// A picture of the card as it is now, taken only when it could be animated, so a control an undo takes away
// can shrink from it after the rebuild has already dropped the control itself.
void CardLayoutOnCardEditor::rememberCardImage() {
    cardImage_ = canAnimate() && card_ != nullptr ? card_->createComponentSnapshot(card_->getLocalBounds(), true, 2.0f)
                                                  : juce::Image();
}

// The card changed under the editor (an undo or redo, a tab switch): re-sync to it without writing, then let
// the controls glide from where they were to where the restore put them. A control the card gained grows in,
// one it lost shrinks away, but only when the card was rebuilt: a tab switch just swaps what is shown.
//
// A glide in flight is not landed first: the controls are drawn part-way, so the new glide starts from there and
// nothing jumps (a second Cmd+Z mid-glide). A re-sync that arrives with no new rebuild while a glide runs is a
// repeat trigger for a change already handled (the restore hook ran first): it leaves the glide alone.
void CardLayoutOnCardEditor::syncAfterOutsideChange() {
    const bool rebuilt = std::exchange(cardRebuilt_, false);
    if (finishGlide_ && !rebuilt)
        return;
    if (finishGlide_) {
        glidePump_.stop();
        finishGlide_ = nullptr;
        glideFrame_ = nullptr;
    }
    writing_ = true; // putting a face's suggestion back rebuilds the body; that is part of this re-sync
    source_->beforeResync();
    writing_ = false;
    const auto before = cells_;
    const auto shapesBefore = groupShapes_;
    const auto beforeImage = cardImage_;
    if (rebuilt)
        neighbours_.forget(); // the restore put every card where it belongs
    syncToCard();
    if (closed_)
        return;
    if (rebuilt && unwrittenFrom().has_value())
        settleNeighbours();
    animateRestore(before, shapesBefore, beforeImage, rebuilt);
    followCard();
}

// Every part no cell holds that stands elsewhere than in `shapesBefore`. The edge of a card whose controls stand freely
// glides only sideways: such a card is at its new height at once, so a control coming back from under it is not cut.
void CardLayoutOnCardEditor::addShapeMoves(std::vector<Move>& moves,
                                           const std::map<juce::String, juce::Rectangle<int>>& shapesBefore,
                                           double ms) const {
    const bool heightGlides = isLaneCard() || surface()->macroId().isNotEmpty();
    for (const auto& [key, rect] : shapesBefore) {
        const auto now = groupShapes_.find(key);
        if (now == groupShapes_.end() || now->second == rect ||
            (key == kCardKey && !heightGlides && now->second.getWidth() == rect.getWidth()))
            continue;
        moves.push_back({key, rect, now->second, ms, false});
    }
}

void CardLayoutOnCardEditor::animateRestore(const std::vector<OnCardCell>& before,
                                            const std::map<juce::String, juce::Rectangle<int>>& shapesBefore,
                                            const juce::Image& beforeImage, bool rebuilt) {
    heldFrom_ = {}; // everything is in the moves below
    if (!canAnimate())
        return;
    const auto rectBefore = [&before](const juce::String& key) -> const OnCardCell* {
        for (const auto& c : before)
            if (c.key == key)
                return &c;
        return nullptr;
    };
    std::vector<Move> moves;
    std::vector<juce::String> arrived;
    for (const auto& cell : cells_) {
        const auto* was = rectBefore(cell.key);
        if (was == nullptr)
            arrived.push_back(cell.key);
        else
            moves.push_back({cell.key, rectDrawnAs(cell, *was), cell.rect, 160.0, false}); // startGlide drops the still
    }
    // A group's title (with its outline) and views glide with the group's controls.
    addShapeMoves(moves, shapesBefore, 160.0);
    // A line between two columns the card now has grows down from its top.
    for (const auto& [key, rect] : groupShapes_)
        if (key.startsWith(kLineKey) && shapesBefore.count(key) == 0)
            moves.push_back({key, rect.withHeight(0), rect, 160.0, false});
    startGlide(std::move(moves));
    if (!rebuilt)
        return;
    // A control hidden by a drop on the zone comes back out of it and goes back into it.
    const auto zoneOf = [this](const juce::String& key) -> std::optional<juce::Point<int>> {
        const auto it = hiddenFrom_.find(key);
        return it == hiddenFrom_.end() ? std::nullopt : std::optional<juce::Point<int>>(it->second);
    };
    for (const auto& key : arrived)
        fadeInControl(key, zoneOf(key));
    for (const auto& was : before)
        if (indexOfCell(was.key) < 0)
            startShrinkGhostOf(beforeImage.getClippedImage(was.drawnRect() * 2), was.drawnRect(), zoneOf(was.key));
}

// A tab switch or a Sync flip changes which controls are on the card without resizing it: the card says so,
// and the outlines are read again.
void CardLayoutOnCardEditor::watchTabs(juce::Component& card) {
    if (auto* body = OnCardSurface(&card).getCardBody()) {
        const auto resync = [self = juce::Component::SafePointer<CardLayoutOnCardEditor>(this)] {
            if (self != nullptr)
                self->triggerAsyncUpdate();
        };
        body->onTabSelected = resync;
        body->onConditionsApplied = resync; // a Sync flip swaps the looks (and again when its motion has landed)
    }
}

int CardLayoutOnCardEditor::indexOfCell(const juce::String& key) const {
    for (int i = 0; i < (int)cells_.size(); ++i)
        if (cells_[(size_t)i].key == key)
            return i;
    return -1;
}

// An outline that survives a write is kept, not rebuilt: the press that started a drop is still being
// delivered to it, and keyboard focus stays where it was.
void CardLayoutOnCardEditor::reconcileOutlines() {
    for (int i = outlines_.size(); --i >= 0;)
        if (indexOfCell(outlines_[i]->getParamId()) < 0)
            outlines_.remove(i);
    for (const auto& cell : cells_) {
        auto* outline = getOutlineForTest(cell.key);
        if (outline == nullptr) {
            outline = outlines_.add(new CardLayoutOutline(cell.key, cell.caption));
            if (const auto module = source_->moduleOf(cell.key); module.isNotEmpty()) {
                outline->setModuleName(module);
                outline->setComponentID(CardLayoutOutline::idFor(module + "." + cardItemKeyParam(cell.key)));
            }
            wireOutline(*outline);
            addAndMakeVisible(outline);
        }
        outline->setPanelOnly(cell.panelOnly);
        outline->setLane(cell.lane);
        outline->setPassThrough(hasSyncLooks() && cell.key == "tempoSync");
        outline->setCaption(cell.caption);
        outline->setCaptionText(cell.captionText);
        outline->setWidgetInk(cell.widgetInk);
        outline->setCell(toOverlay(cell.rect));
    }
}

void CardLayoutOnCardEditor::wireOutline(CardLayoutOutline& outline) {
    const auto key = outline.getParamId();
    outline.onPress = [this, key](const juce::MouseEvent& e) { pressOn(key, e); };
    outline.onDrag = [this](const juce::MouseEvent& e) { dragTo(e); };
    outline.onRelease = [this](const juce::MouseEvent& e) { releaseOn(e); };
    outline.onKey = [this, key](const juce::KeyPress& press) { return handleKey(key, press); };
    outline.onClick = [this, key] {
        openControlPanel(key);
        if (onControlOptions)
            onControlOptions(key);
    };
}

CardLayoutOutline* CardLayoutOnCardEditor::getOutlineForTest(const juce::String& paramId) const {
    for (auto* outline : outlines_)
        if (outline->getParamId() == paramId)
            return outline;
    return nullptr;
}

void CardLayoutOnCardEditor::done() {
    if (closed_ || closing_)
        return;
    flushNudge();
    if (card_ != nullptr && cardHeld_)
        settleCard();
    writeFromHome([this] { source_->sessionDone(); }); // before close() lets the source go
    close(true);
}

void CardLayoutOnCardEditor::cancel() { close(false); }

// Done keeps the layout the writes made; Cancel puts the opening one back, as one more undo step (none when
// the layout is as it opened).
void CardLayoutOnCardEditor::close(bool keep) {
    if (closed_ || closing_)
        return;
    closing_ = true;
    if (std::exchange(widthDrag_, {}).active) {
        widthHandle_->cancelDrag();
        showWidthGuide();
    }
    releaseCardGlide();
    closePanel();
    stopTimer();
    glidePump_.stop();
    fadePump_.stop();
    followPump_.stop();
    followFrame_ = nullptr;
    if (finishGlide_)
        std::exchange(finishGlide_, nullptr)();
    if (finishAddFade_)
        std::exchange(finishAddFade_, nullptr)();
    previewGlides_.clear();
    settleCard();
    ghostPump_.stop();
    ghosts_.clear();
    cancelPendingUpdate();
    escapeKey_.disarm();
    hideZonePump_.stop();
    hideZone_.setVisible(false);
    dropHideProxy();
    drag_ = {};
    groupDrag_ = {};
    groupSession_.discard();
    cancelRename();
    guides_.clear();
    const auto cardBefore = getBounds();
    if (keep) {
        flushNudge();
    } else {
        nudgeKey_ = {};
        laneNudge_ = {};
        liftedParts_.restore();
        dropPendingHide();
        const bool unwritten = unwrittenFrom().has_value();
        neighbours_.sendHome();
        if (unwritten) // the plain card is back first: what a preview moved is no change to record
            source_->sessionEnded();
        source_->restoreOpeningLayout();
    }
    source_->sessionEnded();
    restoreSync();
    if (card_ != nullptr)
        card_->removeComponentListener(this);
    card_ = source_->findCard(); // the one Cancel put back: the fading overlay stays on it
    source_.reset();
    closed_ = true;
    // The keyboard goes back to the canvas, where the card is still selected, not to a button that is fading out.
    if (hasKeyboardFocus(true))
        if (auto* graph = graphEditor_.getComponent())
            graph->grabKeyboardFocus();
    updateMinimapRoom(false);
    setInterceptsMouseClicks(false, false);
    if (!keep)
        hideLeftOutlines(cardBefore);
    followClosingCard();
    fadeTo(0.0f, [this] { finishClose(); });
}

// A Cancel that changed the card took its controls away, or moved them, in one frame: their outlines and grips go in
// that frame too, or they would fade out round nothing. A card that is as it was keeps them for the fade. Hidden, not
// deleted: Esc on an outline closes from inside that outline's own key handler.
void CardLayoutOnCardEditor::hideLeftOutlines(juce::Rectangle<int> cardBefore) {
    const auto shown = card_ != nullptr ? collectCells(*surface(), hasSyncLooks()) : std::vector<OnCardCell>();
    const auto sameCell = [](const OnCardCell& a, const OnCardCell& b) { return a.key == b.key && a.rect == b.rect; };
    if (card_ != nullptr && overlayBoundsFor(card_->getBounds()) == cardBefore &&
        std::equal(shown.begin(), shown.end(), cells_.begin(), cells_.end(), sameCell))
        return;
    for (auto* outline : outlines_)
        outline->setVisible(false);
    for (auto* handle : groupHandles_)
        handle->setVisible(false);
}

// The frame, the bar and the strip under the card stay on the card while they fade, wherever it is drawn: a card that
// goes back to another size glides there.
void CardLayoutOnCardEditor::followClosingCard() {
    auto* graph = graphEditor_.getComponent();
    if (graph == nullptr || card_ == nullptr)
        return;
    const auto gliding = graph->getCardGlide().currentRectFor(card_.getComponent());
    placeOver(gliding.isEmpty() ? card_->getBounds() : gliding);
}

void CardLayoutOnCardEditor::finishClose() {
    setVisible(false);
    if (auto* parent = getParentComponent())
        parent->removeChildComponent(this);
    if (onClosed)
        onClosed();
}

// The whole overlay (outlines, grips, bar) fades together, and the bar (with its glow) grows out of the card's top edge
// on the shared grow of PopupMotion (scale from 40% with a soft overshoot in, down to 4% out; its own durations: 230 ms
// in, 170 ms out); the fade runs as long. Reduce Motion is an 80 ms fade with no scale; with nothing on screen it is
// simply there or gone.
void CardLayoutOnCardEditor::fadeTo(float target, std::function<void()> done) {
    fadePump_.stop();
    const float from = getAlpha();
    const bool reduced = prefersReducedMotion();
    const bool entering = target > from;
    const auto phase = entering ? popup_motion::Phase::In : popup_motion::Phase::Out;
    auto style = popup_motion::growStyle();
    style.inMs = kGrowInMs;
    style.outMs = kGrowOutMs;
    const double ms = reduced ? kReducedFadeMs : popup_motion::durationMs(phase, false, style);
    fadeFrame_ = nullptr;
    if (!canAnimate() || animationsOff()) {
        setAlpha(target);
        editTab_.setGrow(target > 0.0f || reduced ? 1.0f : popup_motion::kGrowOutEndScale);
        if (done)
            done();
        return;
    }
    const auto ease = entering ? easeOutCubic : easeInCubic;
    const float scaleFrom = editTab_.getGrow();
    fadeFrame_ = [this, from, target, ms, ease, reduced, phase, style, scaleFrom](double elapsed) {
        const auto t = (float)juce::jlimit(0.0, 1.0, elapsed / ms);
        setAlpha(from + (target - from) * ease(t));
        if (closed_)
            followClosingCard();
        if (reduced)
            return;
        // The shared curve's progress (0 to 1, a little over in the overshoot), from wherever the bar stands now.
        const float scale =
            popup_motion::frameAt(phase, popup_motion::ease(phase, t, style), {0, 0}, false, style, t).scale;
        const float end = phase == popup_motion::Phase::In ? 1.0f : style.outEndScale;
        const float start = phase == popup_motion::Phase::In ? style.inStartScale : 1.0f;
        const float progress = (scale - start) / (end - start);
        editTab_.setGrow(scaleFrom + (end - scaleFrom) * progress);
    };
    fadePump_.runElapsed(ms, fadeFrame_, std::move(done));
}

bool CardLayoutOnCardEditor::hitTest(int x, int y) {
    if (y < kTabRoom) // above the card only the bar takes the mouse
        return getLocalArea(&editBar_, editBar_.getLocalBounds()).contains(x, y);
    for (auto* outline : outlines_)
        if (outline->isPassThrough() && outline->getHitArea()
                                            .translated((float)outline->getX(), (float)outline->getY())
                                            .contains((float)x, (float)y))
            return false;
    return juce::Component::hitTest(x, y);
}

void CardLayoutOnCardEditor::componentMovedOrResized(juce::Component& component, bool, bool wasResized) {
    if (&component == canvas_.getComponent()) { // a pan or a zoom
        setTransform(component.getTransform());
        if (!closed_)
            updateMinimapRoom(true);
        return;
    }
    if (&component != cardIdentity_ || writing_ || closed_ || measuringCard_)
        return;
    placeOver(component.getBounds());
    if (sizingCard_)
        return;
    followCard();
    if (wasResized && !drag_.pressed && !finishGlide_)
        triggerAsyncUpdate();
}

// The card is rebuilt or gone for a reason that is not ours (an undo, a conditional section flipping,
// the module removed): look for the node's card again once the dust settles.
void CardLayoutOnCardEditor::componentBeingDeleted(juce::Component& component) {
    if (&component != cardIdentity_)
        return;
    cardIdentity_ = nullptr;
    if (!writing_ && !closed_) {
        cardRebuilt_ = true;
        triggerAsyncUpdate();
    }
}

void CardLayoutOnCardEditor::handleAsyncUpdate() {
    if (widthDrag_.active) {
        if (!cardRebuilt_)
            return;      // the drag draws the card
        widthDrag_ = {}; // the card it began on is gone (an undo while the edge is held)
        escapeKey_.disarm();
        widthHandle_->cancelDrag();
        showWidthGuide();
    }
    if (!closed_ && !writing_ && !drag_.moving)
        syncAfterOutsideChange();
}

void CardLayoutOnCardEditor::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.setOrigin(cardOffset()); // everything painted here is in card pixels
    g.setColour(theme.colors.accent);
    // One line over the card's own edge and border, so no second outline shows beside it.
    if (const auto card = surface())
        outline_ = card->cardOutline(cardArea().toFloat(), theme.metrics.cornerRadius);
    juce::Path band;
    band.addRoundedRectangle(outline_.bounds, outline_.radius);
    band.addRoundedRectangle(outline_.bounds.reduced(outline_.width), outline_.innerRadius);
    band.setUsingNonZeroWinding(false);
    g.fillPath(band);
    paintEmptySlots(g);
    paintDropTarget(g);
    g.setColour(theme.colors.accent.withAlpha(theme.metrics.guideAlpha));
    for (const auto& guide : guides_) {
        const auto p = (float)guide.position;
        const auto line = guide.vertical ? juce::Line<float>(p, (float)guide.from, p, (float)guide.to)
                                         : juce::Line<float>((float)guide.from, p, (float)guide.to, p);
        g.drawLine(line, theme.metrics.guideLineWidth);
    }
    if (!addDrag_.ghost.isEmpty()) {
        g.setColour(theme.colors.accent.withAlpha(theme.metrics.guideAlpha));
        g.fillRoundedRectangle(addDrag_.ghost.toFloat(), theme.metrics.cornerRadius);
        g.setColour(theme.colors.accent);
        g.drawRoundedRectangle(addDrag_.ghost.toFloat().reduced(0.75f), theme.metrics.cornerRadius, 1.5f);
    }
}

// Above the card the bar's room; under it one row: the Time and tempo switch (ADSR cards) on the left of
// "+ Add control", which takes the rest.
void CardLayoutOnCardEditor::resized() {
    editTab_.setBounds(0, 0, getWidth(), CardLayoutEditTab::kRoom);
    const auto row = getLocalBounds().removeFromBottom(kAddStripHeight);
    auto strip = row.withTrimmedTop(kAddGap);
    if (const float shown = timeTempoFade_.progress(); shown > 0.0f) {
        timeTempo_.setBounds(strip.removeFromLeft(juce::roundToInt((float)kTimeTempoWidth * shown)));
        strip.removeFromLeft(juce::roundToInt((float)kBarMargin * shown));
    }
    addControl_.setBounds(strip);
    hideZone_.setBounds(row.withTrimmedTop(kAddGap));
    placeWidthHandle();
}

} // namespace synth::ui
