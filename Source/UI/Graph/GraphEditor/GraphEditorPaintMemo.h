#pragma once

// GraphEditorPaintMemo.h
//
// Per-paint memo of the painted macro borders, the canvas memo kept between ticks and paints, and the canvas work
// counters that guard them. Kept out of GraphEditor.h on purpose
// (docs/layout/rendering.md#per-frame-work-does-not-grow-with-the-patch).

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_graphics/juce_graphics.h>
#include <memory>
#include <optional>
#include <unordered_map>

class GraphEditor;
class GraphCanvasHost;
class ModuleComponent;
class CableEndGlide;
namespace synth {
class MacroOwnerIndex;
namespace ui {
class CanvasStaticLayer;
class CableFlowDots;
class CableScopeController;
class SnapshotPanels;
} // namespace ui
} // namespace synth

namespace graph_editor_paint {

/** Message thread only. While alive, GraphEditor::paintedMacroHullBounds on `editor` computes each border once. */
class HullMemoScope {
public:
    explicit HullMemoScope(const GraphEditor& editor);
    ~HullMemoScope();
    HullMemoScope(const HullMemoScope&) = delete;
    HullMemoScope& operator=(const HullMemoScope&) = delete;

private:
    friend class ::GraphEditor;
    const GraphEditor& editor_;
    HullMemoScope* previous_ = nullptr;
    std::unordered_map<juce::String, juce::Rectangle<int>> hulls_;
};

/** Message thread only. What the canvas keeps between ticks and paints (GraphEditorCanvasTick.cpp): a layout
 *  generation, the macro borders measured at it, and the 30 Hz tick's bookkeeping. */
class CanvasMemo : private juce::ChangeListener {
public:
    /** Listens to the editor's graph until destroyed; the graph must outlive it. */
    explicit CanvasMemo(GraphEditor& editor);
    ~CanvasMemo() override;
    CanvasMemo(const CanvasMemo&) = delete;
    CanvasMemo& operator=(const CanvasMemo&) = delete;

    /** Something that can move a card, a cable end or a macro border changed. */
    void layoutChanged() noexcept;
    /** The border stored for `macroId` since the last layoutChanged(), if any. */
    std::optional<juce::Rectangle<int>> hull(const juce::String& macroId) const;
    void storeHull(const juce::String& macroId, juce::Rectangle<int> hull);
    /** The canvas part of GraphEditor::timerCallback(); call after the cached routings were refreshed. */
    void tick();
    /** What the last tick() asked to repaint, in canvas coordinates. */
    juce::Rectangle<int> lastTickArea() const noexcept { return lastTickArea_; }
    /** The cable-end glide on a More toggle (CableEndGlide.h). */
    CableEndGlide& cableEndGlide() noexcept { return *glide_; }
    /** The picture of what the canvas draws under its cards and flow dots (CanvasStaticLayer.h). */
    synth::ui::CanvasStaticLayer& staticLayer() noexcept { return *layer_; }
    /** Where the flow dots sit along each cable, and the frame's dots batched by colour (CableFlowDots.h). */
    synth::ui::CableFlowDots& flowDots() noexcept { return *dots_; }
    /** The live scope beside the cable being looked at (CableScopeController.h). */
    synth::ui::CableScopeController& cableScope() noexcept { return *scope_; }
    /** The cards' snapshot panels (SnapshotPanels.h). */
    synth::ui::SnapshotPanels& snapshotPanels() noexcept { return *snapshotPanels_; }
    /** Which part of each cable GraphContentComponent::paintCables draws: the wire, its flow dots or both. */
    enum class CablePass { WiresAndDots, WiresOnly, DotsOnly };
    CablePass cablePass = CablePass::WiresAndDots;
    /** `editor`'s memo; null while the editor is still being built. */
    static CanvasMemo* of(GraphEditor& editor) noexcept;

private:
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;
    bool routingsMoved();
    struct ActivityRefresh {
        bool lookChanged = false; // some cable is drawn differently now
        bool newlyLive = false;   // ... and at least one of them was in the static layer's picture
    };
    ActivityRefresh refreshCableActivity();
    juce::Rectangle<int> visibleCableArea() const;

    GraphEditor& editor_;
    juce::uint64 generation_ = 1;
    juce::uint64 fittedGeneration_ = 0; // the generation the canvas frame was last fitted at
    juce::uint64 routingSignature_ = 0;
    juce::Rectangle<int> lastTickArea_;
    std::unordered_map<juce::String, juce::Rectangle<int>> hulls_;
    std::unique_ptr<CableEndGlide> glide_;
    std::unique_ptr<synth::ui::CanvasStaticLayer> layer_;
    std::unique_ptr<synth::ui::CableFlowDots> dots_;
    std::unique_ptr<synth::ui::CableScopeController> scope_;
    std::unique_ptr<synth::ui::SnapshotPanels> snapshotPanels_;
};

/** Message thread only. While alive, MacroGroupController::macroHullBounds for `host` measures every border against
 *  one card map built when the scope opened; no card may be added or removed while it is open. */
class CardMapScope {
public:
    explicit CardMapScope(GraphCanvasHost& host);
    ~CardMapScope();
    CardMapScope(const CardMapScope&) = delete;
    CardMapScope& operator=(const CardMapScope&) = delete;
    /** The innermost open scope's cards by node uid when it was opened for `host`, else null. */
    static const std::unordered_map<uint32_t, ModuleComponent*>* cardsFor(const GraphCanvasHost& host);

private:
    const GraphCanvasHost& host_;
    CardMapScope* previous_ = nullptr;
    std::unordered_map<uint32_t, ModuleComponent*> cards_;
};

/** Message thread only. While alive, MacroGroupController::macroPortOwnerFor for `host` answers from one member map
 *  built when the scope opened; the host's macros must not change while it is open. */
class MacroOwnerScope {
public:
    explicit MacroOwnerScope(GraphCanvasHost& host);
    ~MacroOwnerScope();
    MacroOwnerScope(const MacroOwnerScope&) = delete;
    MacroOwnerScope& operator=(const MacroOwnerScope&) = delete;
    /** The innermost open scope's index when it was opened for `host`, else null. */
    static const synth::MacroOwnerIndex* ownersFor(const GraphCanvasHost& host);

private:
    const GraphCanvasHost& host_;
    MacroOwnerScope* previous_ = nullptr;
    std::unique_ptr<synth::MacroOwnerIndex> owners_;
};

/** Counts since the last reset (test seam): borders computed, whole-graph node scans by uuid or node id,
 *  whole-cable-set scans, the cables and macro borders a paint actually drew, canvas frame fits, the plugin card
 *  layout models built to answer where a parameter stands, the canvas reconciles (updateComponents) and the module
 *  cards they built, and the make-room work: layout-unit lists built, units moved and macro-card syncs, and
 * whole-canvas cable passes. */
struct WorkCounters {
    int hullComputations = 0;
    int nodeScans = 0;
    int cableScans = 0; // a ConnectionIndex built: one pass over every cable (ModMatrixEndpoints.h)
    int cablesPainted = 0;
    int hullsPainted = 0;
    int canvasFrameFits = 0;
    int cardLayoutModelBuilds = 0;
    int modRowRefreshes = 0;
    int componentUpdates = 0;
    int cardsBuilt = 0;
    int modTargetReads = 0;   // a card asked its module for every modulation target (ModuleComponentJackLayout.cpp)
    int layoutUnitBuilds = 0; // MacroGroupController::buildLayoutUnits: one pass over every card and macro
    int layoutUnitsMoved = 0; // MacroGroupController::moveUnitBy with a non-zero delta
    int macroCardSyncs = 0;   // GraphEditor::syncMacroCards
    int cablePasses = 0;      // GraphEditor::rebuildVisibleCables: the memo or a before/after snapshot
};

/** Message thread only. */
WorkCounters& workCounters() noexcept;

} // namespace graph_editor_paint
