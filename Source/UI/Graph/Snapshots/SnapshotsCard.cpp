// SnapshotsCard.cpp -- the Snapshots button, the life and place of its panel, and what the card's controls show. Where
// a cable on the ring ends is in SnapshotsCardCables.cpp.
#include "SnapshotsCard.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/HostedSnapshots.h"
#include "Modules/Snapshots/MacroSnapshots.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Modules/Snapshots/RestingValue.h"
#include "ShortcutManager/ShortcutManager.h"
#include "SnapshotPanels.h"
#include "SnapshotRingMotion.h"
#include "SnapshotsPanel.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <utility>

namespace synth::ui {

namespace {
constexpr int kGap = 12;           // between the card and the panel's body
constexpr int kPointerDown = 22;   // from the body's top to the pointer's tip, unless the canvas' edge is in the way
constexpr int kPointerInset = 18;  // the closest the tip comes to the body's top or bottom
constexpr int kViewGap = 4;        // the least left under the body, to the view's bottom edge
constexpr float kPictureScale = 2; // of the picture a removed panel shrinks away as
} // namespace

SnapshotsCard::SnapshotsCard(std::unique_ptr<SnapshotsHost> host)
    : host_(std::move(host))
    , card_(host_->card())
    , map_(host_->map())
    , motionUpdater_(&card_)
    , glide_(std::make_unique<MotionFramePump>(card_)) {
    SnapshotKnobDisplay::Host shown;
    shown.controls = [this] {
        auto controls = host_->controls();
        // A macro around moves this map's own ring, and the panel's knobs with it.
        for (int axis = 0; panel_ != nullptr && axis < kAxes; ++axis)
            controls.push_back({&panel_->knob(axis), panel_->param(axis), kSnapParamIds[axis], false, map_.node});
        return controls;
    };
    shown.laneValue = [this](const SnapshotKnobDisplay::Control& control) -> std::optional<float> {
        const auto lanes = automated_.find(control.node.uid);
        if (lanes == automated_.end() || lanes->second.count(control.paramId) == 0 ||
            !SnapshotPanels::isPlaying(editor()))
            return std::nullopt;
        return liveValueOf(control);
    };
    shown.steppedChanged = [this] { host_->relayOut(); };
    display_ = std::make_unique<SnapshotKnobDisplay>(card_, std::move(shown));

    button_.setComponentID("snapshotsButton");
    setButtonTooltip(button_, host_->saveTip()); // the host's own words from the start, not only after a disable
    button_.dotIsLive = [this] {
        for (int axis = 0; axis < kAxes; ++axis)
            if (knobForChannel(snapshots().channelFor(axis)) == nullptr && sourcesOn(axis) > 0)
                return true;
        return false;
    };
    button_.onClick = [this] {
        if (open_)
            close();
        else
            open();
    };
    card_.addAndMakeVisible(button_);
    card_.addComponentListener(this);
    glide_->onFrame = [this] { return followGlide(); };
    syncButton();
}

SnapshotsCard::~SnapshotsCard() {
    detach(true);
    card_.removeComponentListener(this);
}

void SnapshotsCard::cardGoing() { card_.removeComponentListener(this); }

GraphEditor& SnapshotsCard::editor() const noexcept { return host_->editor(); }
AppUndoManager* SnapshotsCard::undo() const noexcept { return host_->undo(); }

// ---- the panel ----

bool SnapshotsCard::hasFocusInPanel() const { return panel_ != nullptr && panel_->hasKeyboardFocus(true); }

void SnapshotsCard::focus(juce::Component& target) { host_->focus(&target); }

void SnapshotsCard::open(bool animated, bool focusMap) {
    auto* canvas = card_.getParentComponent();
    if (open_ || detached_ || canvas == nullptr)
        return;
    cableEndsWillMove();
    if (panel_ == nullptr)
        panel_ = std::make_unique<SnapshotsPanel>(*this);
    if (panel_->getParentComponent() != canvas)
        canvas->addChildComponent(*panel_);
    open_ = true;
    panel_->setAlwaysOnTop(true);
    panel_->setInterceptsMouseClicks(true, true);
    panel_->sync(false);
    place(true);
    if (auto* panels = SnapshotPanels::of(editor()))
        panels->opened(*this);
    syncButton();
    panel_->setVisible(true);
    animate(true);
    if (!animated)
        motion_.stop(), applyMotion(1.0f, 1.0f);
    panel_->poll();
    cableEndsMoved();
    if (focusMap)
        panel_->focusMap();
}

void SnapshotsCard::close(bool animated, bool returnFocus) {
    if (!open_ || panel_ == nullptr)
        return;
    const bool hadFocus = hasFocusInPanel();
    cableEndsWillMove();
    open_ = false;
    if (auto* panels = SnapshotPanels::of(editor()))
        panels->closed(*this);
    panel_->setInterceptsMouseClicks(false, false);
    syncButton();
    if (returnFocus || hadFocus) { // never leave the keys on something that is going, or that is off
        if (button_.isEnabled() && (moduleCard() != nullptr || card_.isVisible()))
            focus(button_);
        else
            host_->focus(nullptr);
    }
    cableEndsMoved();
    if (animated)
        animate(false);
    else
        finishClose();
}

// Grows out of the button and shrinks back into it, with the pickers' own motion; one that is turned round on its way
// goes on from where it is.
void SnapshotsCard::animate(bool in) {
    using namespace popup_motion;
    const bool reduced = prefersReducedMotion();
    const auto style = growStyle();
    const auto phase = in ? Phase::In : Phase::Out;
    const double ms = durationMs(phase, reduced, style);
    if (ms <= 0.0 || !FadeVisibility::canAnimateIn(&card_)) {
        motion_.stop();
        if (in)
            applyMotion(1.0f, 1.0f);
        else
            finishClose();
        return;
    }
    const bool fresh = in && !motion_.isRunning();
    const auto first = fresh ? frameAt(phase, 0.0f, {}, reduced, style, 0.0f) : Frame{alpha_, scale_, {}};
    const auto last = in ? Frame{} : frameAt(phase, 1.0f, {}, reduced, style, 1.0f);
    applyMotion(first.alpha, first.scale);
    motion_.start(
        motionUpdater_, ms, [](float t) { return t; },
        [this, phase, reduced, style, first, last, fresh](float t) {
            const float eased = ease(phase, t, style);
            if (fresh) {
                const auto f = frameAt(phase, eased, {}, reduced, style, t);
                applyMotion(f.alpha, f.scale);
            } else
                applyMotion(juce::jlimit(0.0f, 1.0f, first.alpha + (last.alpha - first.alpha) * t),
                            first.scale + (last.scale - first.scale) * eased);
        },
        [this, in] {
            if (in)
                applyMotion(1.0f, 1.0f);
            else
                finishClose();
        });
}

void SnapshotsCard::finishClose() {
    motion_.stop();
    if (panel_ != nullptr)
        panel_->setVisible(false);
    applyMotion(1.0f, 1.0f);
}

float SnapshotsCard::buttonCentreY() const { return (float)card_.getY() + button_.getBounds().toFloat().getCentreY(); }

/** The scale is about the button; a gliding card is drawn away from its place, and the panel with it. */
void SnapshotsCard::applyMotion(float alpha, float scale) {
    alpha_ = alpha;
    scale_ = scale;
    if (panel_ == nullptr)
        return;
    const float x = (float)card_.getX() + button_.getBounds().toFloat().getCentreX();
    panel_->setAlpha(alpha);
    panel_->setTransform(
        juce::AffineTransform::scale(scale, scale, x, buttonCentreY()).translated(glideOffset_.x, glideOffset_.y));
}

/** Right of the card, left of it when the right would leave the view and the left would not. The side and the height
    are chosen as it opens and kept while its card moves, so it never flips under the pointer. */
void SnapshotsCard::place(bool opening) {
    if (panel_ == nullptr)
        return;
    const auto card = card_.getBounds();
    const int width = SnapshotsPanel::kBodyWidth, height = panel_->bodyHeight();
    placedHeight_ = height;
    const int middle = juce::roundToInt(buttonCentreY());
    if (opening) {
        const auto view = editor().getVisibleCanvasRect().getSmallestIntegerContainer();
        const bool fitsRight = card.getRight() + kGap + width <= view.getRight();
        const bool fitsLeft = card.getX() - kGap - width >= juce::jmax(0, view.getX());
        onRight_ = fitsRight || !fitsLeft;
        int top = middle - kPointerDown;
        top = juce::jmin(top, view.getBottom() - height - kViewGap);
        top = juce::jmax(top, middle - height + kPointerInset);
        topOffset_ = juce::jmin(top, middle - kPointerInset) - middle;
    }
    const int x = onRight_ || card.getX() - kGap - width < 0 ? card.getRight() + kGap : card.getX() - kGap - width;
    const int y = juce::jmax(0, middle + topOffset_);
    panel_->setBounds(juce::Rectangle<int>(x, y, width, height).expanded(SnapshotsPanel::kMargin));
    panel_->setPointer(x > card.getX(), (float)(middle - y + SnapshotsPanel::kMargin));
    applyMotion(alpha_, scale_);
}

// The top follows the height by no more than the height itself moves, so a view that was panned meanwhile cannot make
// the panel jump. It stays where it went when the panel shrinks again, unless the pointer would lose the button.
void SnapshotsCard::panelHeightMoved() {
    if (!open_ || panel_ == nullptr || panel_->bodyHeight() == placedHeight_)
        return;
    const int height = panel_->bodyHeight(), grown = height - placedHeight_;
    const int before = topOffset_;
    const int top = juce::roundToInt(buttonCentreY()) + topOffset_;
    if (grown > 0) {
        const auto view = editor().getVisibleCanvasRect().getSmallestIntegerContainer();
        const int over = top + height + kViewGap - view.getBottom();
        const int room = top - juce::jmax(0, view.getY() + kViewGap);
        topOffset_ -= juce::jlimit(0, juce::jmax(0, juce::jmin(grown, room)), over);
    } else {
        topOffset_ = juce::jmax(topOffset_, kPointerInset - height);
    }
    place(false);
    if (topOffset_ == before)
        return;
    for (int axis = 0; axis < kAxes; ++axis)
        if (sourcesOn(axis) > 0) // its cable ends on a knob that just moved
            return editor().notifyModuleContentChanged();
}

juce::Path SnapshotsCard::outlineOnCanvas() const {
    if (panel_ == nullptr)
        return {};
    auto shape = panel_->outline();
    const auto at = panel_->getPosition().toFloat();
    shape.applyTransform(juce::AffineTransform::translation(at.x, at.y).followedBy(panel_->getTransform()));
    return shape;
}

// The card's bounds are final at once and only its picture glides, so the panel asks for the drawn offset every frame.
bool SnapshotsCard::followGlide() {
    const auto offset = open_ ? host_->glideOffset() : juce::Point<float>();
    if (offset == glideOffset_)
        return false;
    glideOffset_ = offset;
    applyMotion(alpha_, scale_);
    return true;
}

void SnapshotsCard::componentMovedOrResized(juce::Component&, bool, bool) {
    if (!open_)
        return;
    place(false);
    followGlide();
    glide_->start();
}

void SnapshotsCard::componentVisibilityChanged(juce::Component&) {
    if (card_.isVisible() || !open_)
        return;
    auto* panels = SnapshotPanels::of(editor());
    const auto picture = pictureNow();
    const auto bounds = panel_->getBounds();
    close(false);
    if (panels != nullptr)
        panels->leave(picture, bounds, buttonOnCanvas());
}

juce::Image SnapshotsCard::pictureNow() {
    return FadeVisibility::canAnimateIn(panel_.get())
               ? panel_->createComponentSnapshot(panel_->getLocalBounds(), false, kPictureScale)
               : juce::Image();
}

juce::Point<int> SnapshotsCard::buttonOnCanvas() const {
    return {card_.getX() + button_.getBounds().getCentreX(), juce::roundToInt(buttonCentreY())};
}

void SnapshotsCard::syncPanel() {
    if (open_ && panel_ != nullptr && !detached_)
        panel_->sync(false);
}

void SnapshotsCard::repaintPanel() {
    if (panel_ != nullptr)
        panel_->repaint();
}

// A freed processor's parameters must not be read, so the panel lets go of them before its picture is taken.
void SnapshotsCard::detach(bool processorAlive) {
    if (std::exchange(detached_, true))
        return;
    motion_.stop();
    glide_->stop();
    display_->getPump().stop();
    if (panel_ == nullptr)
        return;
    const bool hadFocus = hasFocusInPanel();
    panel_->detach(processorAlive);
    if (open_) {
        const auto picture = pictureNow();
        if (auto* panels = SnapshotPanels::of(editor()))
            panels->cardGone(*this, picture, panel_->getBounds(), buttonOnCanvas(), hadFocus);
    }
    open_ = false;
    panel_.reset();
}

// Old and new are never bound at once, and the old panel may be running the very code that asks (its Add, its last
// delete, a drag of the ring under an undo): it is let go of now and destroyed on a later message, with its module.
struct SnapshotsCard::RetiredPanel {
    SnapshotsHost::Map map;
    std::unique_ptr<SnapshotsPanel> panel; // goes first
};

bool SnapshotsCard::rebind() {
    if (detached_)
        return false;
    auto next = host_->map();
    if (next.snapshots == map_.snapshots) {
        map_.node = next.node;
        return false;
    }
    auto retired = std::make_shared<RetiredPanel>();
    retired->map = std::exchange(map_, std::move(next));
    retired->panel = std::move(panel_);
    seenGeneration_ = flashedGeneration_ = snapshots().generation();
    rebound_ = true;
    if (auto* old = retired->panel.get()) {
        const bool hadFocus = old->hasKeyboardFocus(true);
        const auto focused = old->focusedStop();
        old->detach(true);
        panel_ = std::make_unique<SnapshotsPanel>(*this);
        if (auto* canvas = old->getParentComponent())
            canvas->addChildComponent(*panel_);
        panel_->takeOver(*old);
        panel_->setAlwaysOnTop(true);
        panel_->setInterceptsMouseClicks(open_, true);
        panel_->setBounds(old->getBounds());
        applyMotion(alpha_, scale_);
        panel_->setVisible(old->isVisible());
        panel_->sync(true);
        if (open_ && hadFocus)
            panel_->focusStop(focused);
        old->setVisible(false);
        old->setInterceptsMouseClicks(false, false);
    }
    syncButton();
    juce::MessageManager::callAsync([retired] { juce::ignoreUnused(retired); });
    return true;
}

bool SnapshotsCard::addFirst(juce::Point<float> at) {
    if (!host_->addFirst(at))
        return false;
    rebind();
    followNow();
    return true;
}

bool SnapshotsCard::handleKey(const juce::KeyPress& key) {
    if (!open_ || !(key == juce::KeyPress(juce::KeyPress::escapeKey) ||
                    key == juce::KeyPress('w', juce::ModifierKeys::commandModifier, 0)))
        return false;
    close(true, true);
    return true;
}

// ---- the title beside the button ----

namespace {
constexpr float kTitleLeft = 24.0f;    // where AppLookAndFeel::drawModulePanelTitle starts it, from the card's edge
constexpr float kTitleTrimmed = 12.0f; // and what it keeps clear at the right
} // namespace

juce::Rectangle<float> SnapshotsCard::titleArea(const SnapshotsCard* snapshots, juce::Rectangle<float> area) {
    return snapshots == nullptr
               ? area
               : area.withRight(cardChipIn(snapshots->button_.getBounds()).getX() - 4.0f + kTitleTrimmed);
}

bool SnapshotsCard::cutsTitleAt(juce::Point<int> cardPoint) const {
    const auto area = titleArea(this, card_.getLocalBounds().toFloat());
    const float right = area.getRight() - kTitleTrimmed;
    if (cardPoint.y > button_.getBottom() || (float)cardPoint.x > right)
        return false;
    const juce::Font font(juce::FontOptions(synth::theme::themeOf(card_).type.h2, juce::Font::bold));
    return juce::GlyphArrangement::getStringWidth(font, title()) > right - kTitleLeft;
}

// ---- the card's tick and its controls ----

namespace {
bool isAnyOwnHandOn(const ModuleSnapshots& snapshots) {
    const auto& params = snapshots.params();
    const auto* hosted = snapshots.hosted();
    return (hosted != nullptr && hosted->isAnyHandOn()) ||
           std::any_of(params.begin(), params.end(), [&](const auto* p) { return snapshots.isHandOn(*p); });
}

/** On one of the knobs the map holds: a macro's are its members'. */
bool isAnyHandOn(const ModuleSnapshots& snapshots) {
    const auto* macro = snapshots.macro();
    return macro != nullptr ? macro->anyMember([](const ModuleSnapshots& share) { return isAnyOwnHandOn(share); })
                            : isAnyOwnHandOn(snapshots);
}
} // namespace

// The lanes of every module whose controls are here: a folded macro's face has several modules' knobs.
void SnapshotsCard::readLanes() {
    automated_.clear();
    const auto& lanesOf = editor().onQueryAutomatedParamsForNode;
    if (!lanesOf)
        return;
    const auto read = [&](juce::AudioProcessorGraph::NodeID node) {
        if (automated_.count(node.uid) == 0)
            automated_[node.uid] = lanesOf(node);
    };
    read(map_.node);
    for (const auto& control : host_->controls())
        read(control.node);
}

float SnapshotsCard::liveValueOf(const SnapshotKnobDisplay::Control& control) const {
    const auto* node = control.hosted ? SnapshotPanels::graphOf(editor()).getNodeForId(control.node) : nullptr;
    return liveValueWithoutCable(node != nullptr ? node->getProcessor() : nullptr, *control.param, control.hosted);
}

void SnapshotsCard::poll() {
    if (detached_)
        return;
    rebind();
    if (std::exchange(rebound_, false))
        editor().notifyModuleContentChanged();
    readLanes();
    if (const int generation = snapshots().generation(); generation != seenGeneration_) {
        const bool first = seenGeneration_ < 0;
        seenGeneration_ = generation;
        const bool hadInputs = std::exchange(hasInputs_, !snapshots().isEmpty());
        if (!first) // the first snapshot gives the module its snapshot inputs, and the last takes them away
            editor().notifyModuleContentChanged();
        // The Pitch jack is a row of its own. Knob edits come here too, and they move no jack.
        if (auto* card = moduleCard();
            card != nullptr && !first && hadInputs != hasInputs_ && snapshots().addedPitchChannel() >= 0) {
            const int height = card->getHeight();
            if (!card->updateLayoutGliding() && card->getHeight() != height)
                editor().handleModuleResized(card);
        }
    }
    syncButton();
    display_->step();
    if (!open_)
        return;
    panel_->poll();
    if (snapshots().selected() < 0 && snapshots().isBlending() && flashedGeneration_ != seenGeneration_) {
        if (isAnyHandOn(snapshots()))
            panel_->flash(snapshots().editTarget());
        flashedGeneration_ = seenGeneration_;
    }
}

void SnapshotsCard::syncButton() {
    button_.setGlyphFilled(!snapshots().isEmpty());
    // As the plugin card's own Open Editor: off while there is nothing to save. An open panel can be closed.
    if (const bool usable = open_ || hasKnobs(); usable != button_.isEnabled()) {
        button_.setEnabled(usable);
        setButtonTooltip(button_, usable ? host_->saveTip() : host_->cannotSaveTip());
    }
    if (button_.getToggleState() != open_)
        button_.setToggleState(open_, juce::dontSendNotification);
}

void SnapshotsCard::followNow() { display_->step(); }

void SnapshotsCard::controlsGoing() { display_->forgetControls(); }

bool SnapshotsCard::reflect(const juce::AudioProcessorParameter* param, float normalized) {
    if (param == nullptr || detached_)
        return false;
    if (const auto* withId = dynamic_cast<const juce::AudioProcessorParameterWithID*>(param);
        withId != nullptr && isSnapParamId(withId->paramID)) {
        if (panel_ != nullptr)
            panel_->reflect(*param, normalized);
        display_->step();
        return true;
    }
    if (!SnapshotKnobDisplay::drives(*param))
        return false;
    display_->step();
    return true;
}

// ---- for the panel ----

void SnapshotsCard::wireKnob(juce::Slider& knob, CardControlGestures& gestures, juce::RangedAudioParameter* param) {
    host_->wireKnob(knob, gestures, param);
}

void SnapshotsCard::showParamMenu(juce::RangedAudioParameter* param, std::optional<juce::Rectangle<int>> screenArea) {
    if (param != nullptr)
        host_->showParamMenu(param, screenArea);
}

void SnapshotsCard::showMenu(juce::PopupMenu& menu, std::optional<juce::Rectangle<int>> screenArea) {
    host_->showMenu(menu, screenArea);
}

bool SnapshotsCard::openModMenu(const juce::KeyPress& key, juce::Component& focused) {
    return host_->openModMenu(key, focused);
}

const ShortcutManager* SnapshotsCard::shortcuts() const { return editor().getCardKeyboard().getShortcutManager(); }
juce::String SnapshotsCard::armedParamId() const { return host_->armedParamId(); }
double SnapshotsCard::armedSinceMs() const { return host_->armedSinceMs(); }

} // namespace synth::ui
