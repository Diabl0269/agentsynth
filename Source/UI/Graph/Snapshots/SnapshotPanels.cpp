// SnapshotPanels.cpp -- see SnapshotPanels.h.
#include "SnapshotPanels.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroSnapshotsHost.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Modules/Snapshots/SnapshotRemoval.h"
#include "SnapshotsCard.h"
#include "SnapshotsPanel.h"
#include "Transport/TransportService.h"
#include "UI/Graph/CableRetractAnimator/CableRetractAnimator.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorPaintMemo.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

LeavingSnapshotsPanel::LeavingSnapshotsPanel(juce::Image picture, juce::Rectangle<int> bounds, juce::Point<int> button)
    : picture_(std::move(picture))
    , button_(button) {
    setInterceptsMouseClicks(false, false);
    setBounds(bounds);
}

double LeavingSnapshotsPanel::durationMs() {
    return popup_motion::durationMs(popup_motion::Phase::Out, prefersReducedMotion(), popup_motion::growStyle());
}

void LeavingSnapshotsPanel::setProgress(float t) {
    using namespace popup_motion;
    const auto style = growStyle();
    const auto frame = frameAt(Phase::Out, ease(Phase::Out, t, style), {}, prefersReducedMotion(), style, t);
    setAlpha(frame.alpha);
    setTransform(juce::AffineTransform::scale(frame.scale, frame.scale, (float)button_.x, (float)button_.y));
}

void LeavingSnapshotsPanel::paint(juce::Graphics& g) { g.drawImage(picture_, getLocalBounds().toFloat()); }

SnapshotPanels::SnapshotPanels(GraphEditor& editor, juce::Component& canvas)
    : editor_(editor)
    , canvas_(canvas) {}

SnapshotPanels::~SnapshotPanels() {
    if (open_ != nullptr)
        open_->panelsGone();
}

SnapshotPanels* SnapshotPanels::of(GraphEditor& editor) noexcept {
    auto* memo = graph_editor_paint::CanvasMemo::of(editor);
    return memo != nullptr ? &memo->snapshotPanels() : nullptr;
}

SnapshotsCard* SnapshotPanels::cardFor(NodeID node) const {
    for (auto* card : editor_.getModuleComponents())
        if (card != nullptr && card->getNodeId() == node)
            return card->getSnapshotsCard();
    if (const auto macroId = macroOf(node); macroId.isNotEmpty())
        return MacroSnapshotsHost::snapshotsOfMacro(editor_, macroId);
    return nullptr;
}

juce::String SnapshotPanels::macroOf(NodeID nodeId) const {
    const auto* node = graphOf(editor_).getNodeForId(nodeId);
    return node != nullptr && isMacroSnapshotsNode(node->getProcessor())
               ? macroOfSnapshotsNode(editor_.getMacros(), node->properties["uuid"].toString())
               : juce::String();
}

// The engine's header is wide, so only this unit of the snapshot cards includes it.
juce::AudioProcessorGraph& SnapshotPanels::graphOf(GraphEditor& editor) { return editor.getAudioEngine().getGraph(); }

bool SnapshotPanels::isPlaying(GraphEditor& editor) {
    return editor.getAudioEngine().getTransport().getPositionSnapshot().playing;
}

juce::String SnapshotPanels::uuidOf(const SnapshotsCard& card) { return card.host().key(); }

void SnapshotPanels::removeLanesToo(TimelineDoc& doc, AppUndoManager& undo) {
    lanes_ = &doc;
    lanesUndo_ = &undo;
}

// An editor on its own has no timeline, so no lane to look for.
void SnapshotPanels::removeSnapshots(NodeID node) {
    if (const auto macroId = macroOf(node); macroId.isNotEmpty()) {
        removeFromMacro(macroId);
        return;
    }
    auto& graph = graphOf(editor_);
    if (lanes_ != nullptr) {
        lanesUndo_->recordCombinedChange(graph, *lanes_, [&] { removeAllSnapshots(graph, *lanes_, node); });
        return;
    }
    const auto edit = [&] {
        auto* n = graph.getNodeForId(node);
        auto* snapshots = n != nullptr ? snapshotsOf(n->getProcessor()) : nullptr;
        if (snapshots == nullptr)
            return;
        removeSnapshotCables(graph, node, *snapshots);
        snapshots->setList({});
    };
    if (auto* undo = editor_.getUndoManager())
        undo->recordStructuralChange(graph, edit);
    else
        edit();
}

// Without a timeline the emptied node goes with the record's own sync.
void SnapshotPanels::removeFromMacro(const juce::String& macroId) {
    auto& graph = graphOf(editor_);
    auto& macros = editor_.getMacros();
    if (lanes_ != nullptr) {
        lanesUndo_->recordGraphTimelineAndMacroChange(graph, *lanes_, macros,
                                                      [&] { removeMacroSnapshots(graph, *lanes_, macros, macroId); });
        return;
    }
    const auto edit = [&] {
        auto* node = macroSnapshotsNode(graph, macros, macroId);
        auto* snapshots = node != nullptr ? snapshotsOf(node->getProcessor()) : nullptr;
        if (snapshots == nullptr)
            return;
        removeSnapshotCables(graph, node->nodeID, *snapshots);
        snapshots->setList({});
        syncMacroSnapshots(graph, macros);
    };
    if (auto* undo = editor_.getUndoManager())
        undo->recordGraphAndMacroChange(graph, macros, edit);
    else
        edit();
}

void SnapshotPanels::addToMacro(const juce::String& macroId, juce::Point<float> at) {
    auto& graph = graphOf(editor_);
    auto& macros = editor_.getMacros();
    const auto edit = [&] {
        auto* node = addMacroSnapshotsNode(graph, macros, macroId);
        auto* snapshots = node != nullptr ? snapshotsOf(node->getProcessor()) : nullptr;
        if (snapshots == nullptr)
            return;
        const float place[] = {at.x, at.y};
        for (auto* param : node->getProcessor()->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param))
                for (int axis = 0; axis < 2; ++axis)
                    if (ranged->paramID == kSnapParamIds[axis])
                        ranged->setValueNotifyingHost(ranged->convertTo0to1(place[axis]));
        auto first = snapshots->capture("Snapshot 1");
        first.position = snapshots->restingRing();
        snapshots->setList({std::move(first)});
        snapshots->setSelected(0);
    };
    if (auto* undo = editor_.getUndoManager())
        undo->recordGraphAndMacroChange(graph, macros, edit);
    else
        edit();
}

void SnapshotPanels::opened(SnapshotsCard& card) {
    if (auto* other = std::exchange(open_, &card); other != nullptr && other != &card)
        other->close();
    openUuid_ = uuidOf(card);
    leaving_.reset();
}

void SnapshotPanels::closed(SnapshotsCard& card) {
    if (open_ != &card)
        return;
    open_ = nullptr;
    openUuid_.clear();
}

void SnapshotPanels::cardGone(SnapshotsCard& card, juce::Image picture, juce::Rectangle<int> bounds,
                              juce::Point<int> button, bool hadFocus) {
    if (open_ != &card)
        return;
    open_ = nullptr;
    openHadFocus_ = hadFocus;
    picture_ = std::move(picture);
    pictureBounds_ = bounds;
    pictureAnchor_ = button;
}

// Undo, a project load and a card rebuild all end here: the same node shows its panel again as if nothing happened,
// and a node that is gone takes its panel with it.
void SnapshotPanels::cardsRebuilt() {
    if (open_ != nullptr || openUuid_.isEmpty())
        return;
    const auto uuid = std::exchange(openUuid_, {});
    for (auto* card : editor_.getModuleComponents())
        if (auto* snapshots = card != nullptr ? card->getSnapshotsCard() : nullptr;
            snapshots != nullptr && uuidOf(*snapshots) == uuid) {
            picture_ = {};
            if (card->isVisible())
                snapshots->open(false, openHadFocus_);
            return;
        }
    for (const auto& macro : editor_.getMacros().getAll())
        if (auto* snapshots = MacroSnapshotsHost::snapshotsOfMacro(editor_, macro.id);
            snapshots != nullptr && uuidOf(*snapshots) == uuid) {
            picture_ = {};
            if (snapshots->host().card().isVisible())
                snapshots->open(false, openHadFocus_);
            return;
        }
    showLeaving();
}

void SnapshotPanels::leave(juce::Image picture, juce::Rectangle<int> bounds, juce::Point<int> button) {
    if (open_ != nullptr) // its card is back already, or another panel took over
        return;
    picture_ = std::move(picture);
    pictureBounds_ = bounds;
    pictureAnchor_ = button;
    showLeaving();
}

// An ungroup changes no node, so no canvas reconcile need follow it.
void SnapshotPanels::macroGone(const juce::String& macroId) {
    if (open_ != nullptr || openUuid_ != MacroSnapshotsHost::keyFor(macroId))
        return;
    openUuid_.clear();
    showLeaving();
}

void SnapshotPanels::showLeaving() {
    const auto picture = std::exchange(picture_, {});
    const double ms = LeavingSnapshotsPanel::durationMs();
    if (!picture.isValid() || ms <= 0.0 || !FadeVisibility::canAnimateIn(&canvas_))
        return;
    leaving_ = std::make_unique<LeavingSnapshotsPanel>(picture, pictureBounds_, pictureAnchor_);
    leaving_->setAlwaysOnTop(true);
    canvas_.addAndMakeVisible(*leaving_);
    leavingUpdater_ = std::make_unique<juce::VBlankAnimatorUpdater>(&canvas_);
    leavingDriver_.start(
        *leavingUpdater_, ms, [](float t) { return t; },
        [this](float t) {
            if (leaving_ != nullptr)
                leaving_->setProgress(t);
        },
        [this] { leaving_.reset(); });
}

bool SnapshotPanels::covers(juce::Point<int> screenPos, const ModuleComponent* except) const {
    if (open_ == nullptr || (except != nullptr && open_->moduleCard() == except) || open_->panel() == nullptr)
        return false;
    const auto* canvas = open_->panel()->getParentComponent();
    return canvas != nullptr && open_->outlineOnCanvas().contains(canvas->getLocalPoint(nullptr, screenPos).toFloat());
}

void SnapshotPanels::excludeFromClip(juce::Graphics& g) const {
    if (open_ == nullptr || open_->panel() == nullptr)
        return;
    auto shape = open_->outlineOnCanvas();
    if (!g.getClipBounds().toFloat().intersects(shape.getBounds()))
        return;
    shape.addRectangle(g.getClipBounds().toFloat().getUnion(shape.getBounds()).expanded(4.0f));
    shape.setUsingNonZeroWinding(false);
    g.reduceClipRegion(shape);
}

// The ring of surface round the dot keeps it a mark of its own on the lit button as at rest (opaque: Neon's surface is
// translucent, and the lit button would show through it).
namespace {
void paintDisc(juce::Graphics& g, juce::Point<float> centre, float radius, juce::Colour colour) {
    g.setColour(colour);
    g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre));
}
} // namespace

bool SnapshotPanels::paintButtonDot(juce::Graphics& g, const graph_editor_types::VisibleCable& cable,
                                    const CableRetractAnimator& motion) const {
    if (!cable.endsOnSnapshotsButton)
        return false;
    const auto colour = SnapshotsCard::cableEndColour(editor_, cable);
    if (motion.isGrowing(cable.id)) {
        paintDisc(g, motion.grown(cable).p2, SnapshotsButton::kDotRadius,
                  colour.withMultipliedAlpha(motion.growOpacity()));
        return true;
    }
    paintDisc(g, cable.p2, SnapshotsButton::kDotRadius + SnapshotsButton::kDotGap,
              synth::theme::windowBackgroundFor(synth::theme::themeOf(editor_)));
    paintDisc(g, cable.p2, SnapshotsButton::kDotRadius, colour);
    return true;
}

void SnapshotPanels::paintLeavingButtonDots(juce::Graphics& g, const CableRetractAnimator& motion) const {
    for (const auto& ghost : motion.ghosts())
        if (ghost.endsOnSnapshotsButton)
            paintDisc(g, ghost.p2, SnapshotsButton::kDotRadius,
                      SnapshotsCard::cableEndColour(editor_, ghost).withMultipliedAlpha(motion.opacity()));
    for (const auto& macro : editor_.getMacros().getAll())
        if (const auto* snapshots = MacroSnapshotsHost::snapshotsOfMacro(editor_, macro.id))
            for (const auto& cable : snapshots->undrawnCables())
                paintButtonDot(g, cable, motion); // draws none that ends on a panel knob
}

// The panel is a surface of its own: a cable let go on it, but on none of its knobs, is offered the ring's inputs as on
// the button, and never reaches whatever lies under it.
bool SnapshotPanels::offerDrop(ModuleComponent& source, int sourceJack, bool drives, juce::Point<int> screenPos) {
    if (covers(screenPos)) {
        if (drives && &source != open_->moduleCard() && !open_->connectAt(source.getNodeId(), sourceJack, screenPos))
            open_->takeDrop(source.getNodeId(), sourceJack, screenPos);
        return true;
    }
    auto* snapshots = drives ? buttonAt(screenPos, &source) : nullptr;
    if (snapshots == nullptr)
        return false;
    snapshots->takeDrop(source.getNodeId(), sourceJack, screenPos);
    return true;
}

SnapshotsCard* SnapshotPanels::buttonAt(juce::Point<int> screenPos, const ModuleComponent* except) const {
    for (int i = canvas_.getNumChildComponents(); --i >= 0;) {
        auto* child = canvas_.getChildComponent(i);
        auto* module = dynamic_cast<ModuleComponent*>(child);
        auto* macro = module == nullptr ? MacroSnapshotsHost::snapshotsOn(*child) : nullptr;
        const auto local = child->getLocalPoint(nullptr, screenPos);
        if ((module == nullptr && macro == nullptr) || (module != nullptr && module == except) || !child->isVisible() ||
            !child->getLocalBounds().contains(local))
            continue;
        auto* snapshots = module != nullptr ? module->getSnapshotsCard() : macro;
        return snapshots != nullptr && snapshots->isOverButton(local) ? snapshots : nullptr;
    }
    return nullptr;
}

bool SnapshotPanels::overMacroButton(juce::Point<int> screenPos) const {
    const auto* snapshots = buttonAt(screenPos, nullptr);
    return snapshots != nullptr && snapshots->moduleCard() == nullptr;
}

bool SnapshotPanels::dragOverMacro(juce::Point<int> screenPos, bool drives) {
    const bool onPanel = covers(screenPos);
    auto* target = !drives ? nullptr : onPanel ? open_ : buttonAt(screenPos, nullptr);
    if (target != nullptr && target->moduleCard() != nullptr)
        target = nullptr;
    for (const auto& macro : editor_.getMacros().getAll())
        if (auto* snapshots = MacroSnapshotsHost::snapshotsOfMacro(editor_, macro.id))
            snapshots->setDropChannel(
                snapshots != target ? -1
                : onPanel ? snapshots->channelForPoint(snapshots->host().card().getLocalPoint(nullptr, screenPos))
                          : ModuleComponent::kSnapshotsButtonDropChannel);
    return target != nullptr;
}

bool SnapshotPanels::handleKey(const juce::KeyPress& key) { return open_ != nullptr && open_->handleKey(key); }

} // namespace synth::ui
