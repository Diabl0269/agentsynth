// SnapshotPanels.cpp -- see SnapshotPanels.h.
#include "SnapshotPanels.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Modules/Snapshots/SnapshotRemoval.h"
#include "SnapshotsCard.h"
#include "SnapshotsPanel.h"
#include "UI/Graph/CardOrder.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorPaintMemo.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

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
    return nullptr;
}

juce::String SnapshotPanels::uuidOf(const SnapshotsCard& card) {
    const auto id = card.card().getNodeId();
    if (auto* node = card.editor().getAudioEngine().getGraph().getNodeForId(id))
        if (const auto uuid = node->properties["uuid"].toString(); uuid.isNotEmpty())
            return uuid;
    return "node:" + juce::String(id.uid);
}

void SnapshotPanels::removeLanesToo(TimelineDoc& doc, AppUndoManager& undo) {
    removeAll_ = [this, &doc, &undo](NodeID node) {
        auto& graph = editor_.getAudioEngine().getGraph();
        undo.recordCombinedChange(graph, doc, [&] { removeAllSnapshots(graph, doc, node); });
    };
}

// An editor on its own has no timeline, so no lane to look for.
void SnapshotPanels::removeSnapshots(NodeID node) {
    if (removeAll_) {
        removeAll_(node);
        return;
    }
    auto& graph = editor_.getAudioEngine().getGraph();
    const auto edit = [&] {
        auto* n = graph.getNodeForId(node);
        auto* snapshots = n != nullptr ? snapshotsOf(n->getProcessor()) : nullptr;
        if (snapshots == nullptr)
            return;
        for (int axis = 0; axis < kSnapAxes; ++axis)
            for (const auto& c : graph.getConnections())
                if (c.destination.nodeID == node && c.destination.channelIndex == snapshots->channelFor(axis))
                    graph.removeConnection(c);
        snapshots->setList({});
    };
    if (auto* undo = editor_.getUndoManager())
        undo->recordStructuralChange(graph, edit);
    else
        edit();
}

void SnapshotPanels::opened(SnapshotsCard& card) {
    if (auto* other = std::exchange(open_, &card); other != nullptr && other != &card)
        other->close();
    openUuid_ = uuidOf(card);
    ghost_.reset();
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
    showGhost();
}

void SnapshotPanels::showGhost() {
    const auto picture = std::exchange(picture_, {});
    if (!picture.isValid() || !FadeVisibility::canAnimateIn(&canvas_))
        return;
    ghost_ = std::make_unique<control_motion::ShrinkGhost>(picture, pictureBounds_, control_motion::Axis::both,
                                                           prefersReducedMotion());
    ghost_->setAlwaysOnTop(true);
    if (!prefersReducedMotion())
        ghost_->travelTo(pictureAnchor_);
    canvas_.addAndMakeVisible(*ghost_);
    ghostUpdater_ = std::make_unique<juce::VBlankAnimatorUpdater>(&canvas_);
    ghostDriver_.start(
        *ghostUpdater_, ghost_->durationMs(), [](float t) { return t; },
        [this](float t) {
            if (ghost_ != nullptr)
                ghost_->setProgress(t);
        },
        [this] { ghost_.reset(); });
}

bool SnapshotPanels::covers(juce::Point<int> screenPos, const ModuleComponent* except) const {
    if (open_ == nullptr || &open_->card() == except || open_->panel() == nullptr)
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
bool SnapshotPanels::paintButtonDot(juce::Graphics& g, const graph_editor_types::VisibleCable& cable) const {
    if (!cable.parkedEnd)
        return false;
    const auto* snapshots = cardFor(NodeID{cable.destNodeId});
    if (snapshots == nullptr || !snapshots->isSnapChannel(cable.destChannel))
        return false;
    const auto disc = [&](float radius, juce::Colour colour) {
        g.setColour(colour);
        g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(cable.p2));
    };
    disc(SnapshotsButton::kDotRadius + SnapshotsButton::kDotGap,
         synth::theme::windowBackgroundFor(synth::theme::themeOf(editor_)));
    disc(SnapshotsButton::kDotRadius, SnapshotsPanel::cableEndColour(editor_, cable));
    return true;
}

// The panel is a surface of its own: a cable let go on it, but on none of its knobs, is offered the ring's inputs as on
// the button, and never reaches whatever lies under it.
bool SnapshotPanels::offerDrop(ModuleComponent& source, int sourceJack, bool drives, juce::Point<int> screenPos) {
    if (covers(screenPos)) {
        if (drives && &source != &open_->card())
            open_->takeDrop(source.getNodeId(), sourceJack, screenPos);
        return true;
    }
    if (!drives)
        return false;
    for (auto* card : cardsTopDown(editor_.getModuleComponents())) {
        if (!card->isVisible() || card == &source ||
            !card->getLocalBounds().contains(card->getLocalPoint(nullptr, screenPos)))
            continue;
        auto* snapshots = card->getSnapshotsCard();
        if (snapshots == nullptr || !snapshots->isOverButton(card->getLocalPoint(nullptr, screenPos)))
            return false;
        snapshots->takeDrop(source.getNodeId(), sourceJack, screenPos);
        return true;
    }
    return false;
}

bool SnapshotPanels::handleKey(const juce::KeyPress& key) { return open_ != nullptr && open_->handleKey(key); }

} // namespace synth::ui
