// The pick-on-canvas layer: hit-testing the cards, the outlines and the pointer's label, the choice list, and handing
// wheel scrolling on to the canvas underneath so the user can reach a module that is out of view.

#include "ModDotCanvasPicker.h"

#include "ModDotPalette.h"
#include "UI/Graph/CardOrder.h"
#include "UI/Graph/CardOutline.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/Snapshots/SnapshotPanels.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr float kJackMark = 18.0f, kJackHover = 22.0f;
constexpr float kKnobRadius = 8.0f;
constexpr float kRestLine = 0.65f, kFadeBack = 0.62f, kHoverFill = 0.09f;

juce::Colour canvasGround(const juce::Component& c) {
    return dynamic_cast<synth::theme::AppLookAndFeel*>(&c.getLookAndFeel()) != nullptr
               ? synth::theme::themeOf(c).colors.bg1
               : juce::Colours::black;
}

// Keeps the outlines of the cards under the open snapshots panel off it: the layer lies over both, in the editor's
// space, and the panel's outline is in the canvas'.
void keepOffSnapshotsPanel(juce::Graphics& g, const juce::Component& layer, GraphEditor& editor) {
    const auto* panels = SnapshotPanels::of(editor);
    const auto& cards = editor.getModuleComponents();
    const auto* canvas = panels != nullptr && !cards.isEmpty() ? cards.getFirst()->getParentComponent() : nullptr;
    if (canvas == nullptr)
        return;
    const auto origin = layer.getLocalPoint(canvas, juce::Point<float>());
    const float zoom = layer.getLocalPoint(canvas, juce::Point<float>(1.0f, 0.0f)).x - origin.x;
    if (zoom <= 0.0f)
        return;
    const auto toLayer = juce::AffineTransform::scale(zoom).translated(origin.x, origin.y);
    g.addTransform(toLayer);
    panels->excludeFromClip(g);
    g.addTransform(toLayer.inverted());
}
} // namespace

ModDotCanvasPicker::ModDotCanvasPicker(GraphEditor& editor, Rules rules)
    : editor_(editor)
    , rules_(std::move(rules)) {
    setInterceptsMouseClicks(true, true); // the choice list is a child; the label takes nothing
    setWantsKeyboardFocus(true); // a press here takes the keys from the panel's window, so Esc still stops the mode
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    setTitle(rules_.title);
    setComponentID("modDotCanvasPicker");
    addChildComponent(label_);
}

ModDotCanvasPicker::ModDotCanvasPicker(GraphEditor& editor,
                                       std::function<bool(juce::AudioProcessorGraph::NodeID)> isEligible)
    : ModDotCanvasPicker(editor, Rules{[isEligible = std::move(isEligible)](const Hit& hit) {
                                           return Verdict{hit.kind == Hit::Kind::Module && isEligible(hit.node), {}};
                                       },
                                       /*knobs=*/false, "Pick a module"}) {}

ModDotCanvasPicker::~ModDotCanvasPicker() = default;

void ModDotCanvasPicker::begin() {
    editor_.addAndMakeVisible(*this);
    setBounds(editor_.getLocalBounds());
    toFront(false);
    targetsChanged();
    mode_.setShown(true);
}

void ModDotCanvasPicker::end() {
    setInterceptsMouseClicks(false, false);
    setWantsKeyboardFocus(false);
    closeChoices();
    label_.hide();
    if (hasKeyboardFocus(false))
        giveAwayKeyboardFocus();
    hovered_ = std::nullopt;
    outline_.setShown(false);
    mode_.onSettled = [this] { leaveParent(); };
    mode_.setShown(false);
    if (!mode_.isFading())
        leaveParent();
}

void ModDotCanvasPicker::leaveParent() {
    setVisible(false);
    if (auto* parent = getParentComponent())
        parent->removeChildComponent(this);
}

void ModDotCanvasPicker::parentSizeChanged() {
    if (auto* parent = getParentComponent())
        setBounds(parent->getLocalBounds());
}

// ---- what is there ----

// The spots are found with the hit tests a press uses, so a mark never stands where a press would do something else.
std::vector<ModDotCanvasPicker::Hit> ModDotCanvasPicker::spotsOf(ModuleComponent& card) const {
    std::vector<Hit> spots;
    const auto addJack = [&](juce::Point<int> centre) {
        const auto port = card.getPortForPoint(centre);
        if (!port.has_value())
            return;
        const Hit hit{Hit::Kind::Jack, card.getNodeId(), port->area, port->index, port->isInput, port->isMidi};
        if (std::none_of(spots.begin(), spots.end(), [&hit](const Hit& s) { return s.sameAs(hit); }))
            spots.push_back(hit);
    };
    if (auto* processor = card.getModule()) {
        if (processor->acceptsMidi())
            addJack(card.getMidiPortCenter(false));
        if (processor->producesMidi())
            addJack(card.getMidiPortCenter(true));
        for (const int i : card.drawnInputJackIndices())
            addJack(card.getPortCenter(i, true));
        auto* module = dynamic_cast<ModuleBase*>(processor);
        const int outs =
            module != nullptr ? module->getVisibleOutputPortCount() : processor->getTotalNumOutputChannels();
        for (int i = 0; i < outs; ++i)
            addJack(card.getPortCenter(i, false));
    }
    if (rules_.knobs)
        for (const auto& knob : card.modTargetPorts())
            spots.push_back({Hit::Kind::Knob, card.getNodeId(), knob.area, knob.index, true, false});
    return spots;
}

void ModDotCanvasPicker::targetsChanged() {
    marks_.clear();
    for (auto* card : editor_.getModuleComponents()) {
        if (card == nullptr || !card->isVisible())
            continue;
        CardMarks marks;
        marks.node = card->getNodeId();
        for (auto& spot : spotsOf(*card))
            if (rules_.judge(spot).pickable)
                marks.spots.push_back(spot);
        Hit body;
        body.node = marks.node;
        marks.pickable = !marks.spots.empty() || rules_.judge(body).pickable;
        marks_.push_back(std::move(marks));
    }
    repaint();
}

const ModDotCanvasPicker::CardMarks* ModDotCanvasPicker::marksOf(juce::AudioProcessorGraph::NodeID node) const {
    const auto it = std::find_if(marks_.begin(), marks_.end(), [node](const CardMarks& m) { return m.node == node; });
    return it != marks_.end() ? &*it : nullptr;
}

std::optional<ModDotCanvasPicker::Hit> ModDotCanvasPicker::hitAt(juce::Point<int> screenPoint) const {
    if (const auto* panels = SnapshotPanels::of(editor_); panels != nullptr && panels->covers(screenPoint))
        return std::nullopt; // the card under the panel is not what the pointer is on
    for (auto* card : cardsTopDown(editor_.getModuleComponents())) {
        const auto local = card->getLocalPoint(nullptr, screenPoint);
        if (!card->isVisible() || !card->getLocalBounds().contains(local))
            continue;
        if (const auto port = card->getPortForPoint(local))
            return Hit{Hit::Kind::Jack, card->getNodeId(), port->area, port->index, port->isInput, port->isMidi};
        if (rules_.knobs)
            if (const auto knob = card->getModTargetPortForPoint(local))
                return Hit{Hit::Kind::Knob, card->getNodeId(), knob->area, knob->index, true, false};
        Hit body;
        body.node = card->getNodeId();
        return body;
    }
    return std::nullopt;
}

juce::AudioProcessorGraph::NodeID ModDotCanvasPicker::eligibleNodeAt(juce::Point<int> screenPoint) const {
    const auto hit = hitAt(screenPoint);
    return hit.has_value() && hit->kind == Hit::Kind::Module && rules_.judge(*hit).pickable
               ? hit->node
               : juce::AudioProcessorGraph::NodeID();
}

std::optional<ModDotCanvasPicker::Hit> ModDotCanvasPicker::eligibleJackAt(juce::Point<int> screenPoint) const {
    const auto hit = hitAt(screenPoint);
    return hit.has_value() && hit->kind != Hit::Kind::Module && rules_.judge(*hit).pickable ? hit : std::nullopt;
}

// ---- the pointer ----

void ModDotCanvasPicker::setHovered(std::optional<Hit> hit, bool pickable) {
    if (hit.has_value() == hovered_.has_value() && (!hit.has_value() || hit->sameAs(*hovered_)))
        return;
    hovered_ = hit;
    if (hit.has_value()) {
        outlined_ = hit;
        outlinedPickable_ = pickable;
    }
    outline_.setShown(hit.has_value());
    repaint();
}

void ModDotCanvasPicker::mouseMove(const juce::MouseEvent& e) {
    if (choiceList() != nullptr)
        return; // the list is about the module it opened on: its outline stays
    const auto hit = hitAt(e.getScreenPosition());
    const auto verdict = hit.has_value() ? rules_.judge(*hit) : Verdict{};
    const auto* marks = hit.has_value() ? marksOf(hit->node) : nullptr;
    const bool live = verdict.pickable || (marks != nullptr && marks->pickable);
    setHovered(live ? hit : std::nullopt, verdict.pickable);
    label_.showAt(verdict.label, e.getEventRelativeTo(this).getPosition());
}

void ModDotCanvasPicker::mouseExit(const juce::MouseEvent&) {
    if (choiceList() != nullptr)
        return;
    setHovered(std::nullopt, false);
    label_.hide();
}

void ModDotCanvasPicker::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    closeChoices(); // a press beside the open list closes it, and still picks what it is on
    if (!e.mods.isLeftButtonDown())
        return;
    const auto screen = e.getScreenPosition();
    if (const auto hit = hitAt(screen); hit.has_value() && rules_.judge(*hit).pickable && onPicked)
        onPicked(*hit, screen);
}

void ModDotCanvasPicker::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    closeChoices(); // the module it is about moves away from under it
    if (auto* parent = getParentComponent())
        parent->mouseWheelMove(e.getEventRelativeTo(parent), wheel);
    repaint();
}

bool ModDotCanvasPicker::keyPressed(const juce::KeyPress& key) {
    if (handleChoiceKey(key))
        return true;
    if (key != juce::KeyPress::escapeKey)
        return false;
    if (onEscape)
        onEscape();
    return true;
}

// ---- the list ----

PickChoiceList* ModDotCanvasPicker::choiceList() const noexcept {
    return choices_ != nullptr && !choices_->isClosing() ? choices_.get() : nullptr;
}

void ModDotCanvasPicker::closeChoices() {
    if (auto* open = choiceList())
        open->dismiss();
}

bool ModDotCanvasPicker::handleChoiceKey(const juce::KeyPress& key) {
    auto* open = choiceList();
    return open != nullptr && open->handleKey(key);
}

void ModDotCanvasPicker::showChoices(const juce::String& header, std::vector<PickChoice> choices,
                                     juce::Point<int> screenPoint, std::function<void(int)> onPick) {
    closeChoices();
    label_.hide();
    retiredChoices_ = std::move(choices_); // it may still be fading out
    choices_ = std::make_unique<PickChoiceList>(header, std::move(choices));
    choices_->onPick = std::move(onPick);
    choices_->showAt(*this, getLocalPoint(nullptr, screenPoint), /*closeOnPressOutside=*/false);
}

// ---- painting ----

// On the card's body with its corner radius (CardOutline.h), so an outline follows the card's corners.
juce::Rectangle<float> ModDotCanvasPicker::bodyOf(const juce::Component& card) const {
    return cardBodyRect(getLocalArea(&card, card.getLocalBounds()).toFloat());
}

juce::Rectangle<float> ModDotCanvasPicker::areaOf(const ModuleComponent& card, const Hit& spot) const {
    const auto area = getLocalArea(&card, spot.area).toFloat();
    return spot.kind == Hit::Kind::Knob ? area.expanded(2.0f) : area.withSizeKeepingCentre(kJackMark, kJackMark);
}

void ModDotCanvasPicker::paint(juce::Graphics& g) {
    if (mode_.value() <= 0.0f)
        return;
    const juce::Graphics::ScopedSaveState unclipped(g);
    keepOffSnapshotsPanel(g, *this, editor_);
    paintRest(g);
    if (outlined_.has_value() && outline_.value() > 0.0f)
        paintHovered(g);
}

void ModDotCanvasPicker::paintRest(juce::Graphics& g) const {
    const float amount = mode_.value();
    const auto accent = modDotPaletteFor(*this).accent;
    const auto ground = canvasGround(*this).withAlpha(kFadeBack * amount);
    const float radius = synth::theme::themeOf(*this).metrics.cornerRadius;
    juce::Component* canvas = nullptr;
    for (auto* card : editor_.getModuleComponents()) {
        if (card == nullptr || !card->isVisible())
            continue;
        canvas = card->getParentComponent();
        const auto* marks = marksOf(card->getNodeId());
        if (marks != nullptr && marks->pickable) {
            g.setColour(accent.withAlpha(kRestLine * amount));
            g.drawRoundedRectangle(bodyOf(*card).reduced(0.5f), radius, 1.0f);
        } else {
            g.setColour(ground);
            g.fillRoundedRectangle(bodyOf(*card), radius);
        }
    }
    if (canvas == nullptr)
        return;
    g.setColour(ground);
    for (auto* child : canvas->getChildren()) // a folded macro has nothing to pick
        if (child->isVisible() && isFoldedMacroCard(*child))
            g.fillRoundedRectangle(getLocalArea(child, child->getLocalBounds()).toFloat(), kMacroCardCornerRadius);
}

void ModDotCanvasPicker::paintHovered(juce::Graphics& g) const {
    const float amount = outline_.value() * mode_.value();
    const auto accent = modDotPaletteFor(*this).accent;
    const float radius = synth::theme::themeOf(*this).metrics.cornerRadius;
    for (auto* card : editor_.getModuleComponents()) {
        if (card == nullptr || card->getNodeId() != outlined_->node)
            continue;
        if (outlined_->kind == Hit::Kind::Module && outlinedPickable_) {
            g.setColour(accent.withAlpha(kHoverFill * amount));
            g.fillRoundedRectangle(bodyOf(*card), radius);
        }
        g.setColour(accent.withAlpha(amount));
        g.drawRoundedRectangle(bodyOf(*card), radius, 2.0f);
        if (const auto* marks = marksOf(outlined_->node))
            for (const auto& spot : marks->spots) {
                const bool knob = spot.kind == Hit::Kind::Knob;
                const auto area = areaOf(*card, spot);
                g.setColour(accent.withAlpha((knob ? 0.55f : 1.0f) * amount));
                g.drawRoundedRectangle(area.reduced(0.75f), knob ? kKnobRadius : area.getWidth() * 0.5f,
                                       knob ? 1.0f : 1.5f);
            }
        if (outlined_->kind == Hit::Kind::Module || !outlinedPickable_)
            continue;
        const bool knob = outlined_->kind == Hit::Kind::Knob;
        auto area = areaOf(*card, *outlined_);
        if (!knob)
            area = area.withSizeKeepingCentre(kJackHover, kJackHover);
        const float round = knob ? kKnobRadius : kJackHover * 0.5f;
        g.setColour(accent.withAlpha((knob ? 0.16f : 0.22f) * amount));
        g.fillRoundedRectangle(area, round);
        g.setColour(accent.withAlpha(amount));
        g.drawRoundedRectangle(area.reduced(1.0f), round, 2.0f);
    }
}

} // namespace synth::ui
