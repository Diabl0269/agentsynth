// MacroGroupController.h
//
// Macro grouping/membership/collapse, macro geometry + card jacks, macro port CRUD, the
// port-crossing-plan math, and the bypass/mute fan-out (docs/macros/macros.md, docs/macros/ports.md).
// Reaches its owning canvas only through GraphCanvasHost — see that header for the narrow seam
// this depends on. GraphEditor holds one instance (`macroController_`) and forwards its own
// (unchanged) public macro API to it; the `synth::MacroSet` state itself stays on GraphEditor
// (see GraphCanvasHost::macroSet()'s comment for why) and is reached through the host on every
// call.
//
// NOT everything macro-related moved here. A handful of methods construct a
// `MacroCardComponent(GraphEditor&, ...)` or a `juce::Component::SafePointer<GraphEditor>` for an
// async dialog/popup callback — both need a genuine GraphEditor&, which this class deliberately
// cannot obtain through GraphCanvasHost. Those stay implemented on GraphEditor (their PUBLIC
// signatures are unchanged either way): syncMacroCards()/dockMacroPortWidgets() callers now call
// through this class only for dockMacroPortWidgets (moved; no SafePointer/Component need),
// GraphEditor::syncMacroCards() itself, the macro chip-drag quartet (begin/drag/finalize/
// cancelMacroCardDrag — thin wrappers over GraphEditor's own selection-drag primitives),
// categoryPreviewColour() (needs getLookAndFeel()), and six SafePointer-based
// prompt/menu builders: requestGroupSelectionIntoMacro()/showMacroAutoPortModal(),
// promptRenameMacro(), buildMacroColourPicker()/promptRecolourMacro()/
// createMacroColourPickerForTest(), buildMacroMenu(), promptConfigureMacroIO(),
// promptRenameMacroPort().
//
// Self-contained header: never includes GraphEditor.h (GraphEditor.h includes THIS header to
// declare its `macroController_` member, so the reverse would cycle). Implementation split across
// sibling MacroGroupController*.cpp files in this directory.
#pragma once

#include "MacroSet.h"
#include "Modules/MacroPortShape.h"
#include "UI/Graph/CableColour.h"
#include "UI/Graph/GraphCanvasHost.h"
#include "UI/Graph/InsertGap/InsertGap.h"
#include "UI/Layout/LayoutUtil.h"
#include "UI/Macros/MacroPortConfigDialog/MacroPortConfigDialog.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

class ModuleBase;
class MacroCardComponent;
namespace synth::ui {
class MacroColourGlide;
}

class MacroGroupController {
public:
    explicit MacroGroupController(GraphCanvasHost& host);
    ~MacroGroupController(); // out of line: MacroColourGlide is incomplete here

    // ---- Nested types (aliased on GraphEditor as `using X = MacroGroupController::X;`) --------

    /** The MacroPort `nodeId` fronts, and the macro that owns it, resolved together. `macro` is
     *  null when `nodeId` doesn't front any macro's port. See GraphEditor::MacroPortOwner for the full contract. */
    struct MacroPortOwner {
        const synth::Macro* macro = nullptr;
        const synth::MacroPort* port = nullptr;
    };

    /** One box of a collapsed card's content preview: a direct MODULE member (a port node is excluded), or a macro
     * nested directly in this one, which previews as ONE box (docs/layout/macro-cards.md#nested-macros). Live bounds,
     * so the card's preview scales them into itself. See GraphEditor::MacroMemberPreview. */
    struct MacroMemberPreview {
        juce::Rectangle<int> bounds; // a nested macro: its footprint (its border while open, its card while folded)
        synth::ui::ModuleCategory category = synth::ui::ModuleCategory::Utility;
        uint32_t nodeUid = 0;            // the module's node id; 0 for a nested macro
        ModuleComponent* comp = nullptr; // its card on the canvas (hidden while the macro is collapsed)
        juce::String macroId;            // a nested macro's id; empty for a module
        juce::Colour colour;             // a nested macro's colour
        bool isMacro() const noexcept { return macroId.isNotEmpty(); }
    };

    /** One port's on-card jack, in the collapsed card's OWN local coordinates (add the live
     *  card's top-left — macroCableAnchorBounds — for canvas coords). Inputs run down the card's
     *  left edge, outputs down its right edge, each side ordered by MacroPort::order — the SAME
     *  order macroPortRowsForDialog sorts by, so a port's jack position and its row in the
     *  Configure I/O dialog always agree on which port is "first". The ONE layout definition:
     *  MacroCardComponent::paint(), buildVisibleCables()'s boundary-cable anchoring, and
     *  endConnectionDrag()'s jack hit-test all read this rather than recomputing it, so the drawn
     *  dot, the anchored cable and the drop target can never drift apart
     *  (docs/macros/ports.md#cable-rendering-across-the-boundary). Aliased as GraphEditor::MacroCardPort. */
    struct MacroCardPort {
        juce::String nodeUuid;
        bool isInput = false;
        synth::MacroPortKind kind = synth::MacroPortKind::AudioCV;
        juce::String name;
        juce::Point<int> jackPos;           // card-local
        int row = 0;                        // index within its side, 0 = topmost
        int visibleJack = -1;               // -1 = the whole port; 0/1 = the Left/Right row of a Stereo port
        int order = 0;                      // the MacroPort's order, kept across a shape change
        juce::Rectangle<int> labelArea;     // card-local; where the name is painted when names are visible
        std::optional<juce::Colour> colour; // unset -> kind tint fallback
    };

    /** One port's docked widget on an OPEN macro, in canvas coordinates. Rows are 16px, from just
     *  below the chip row, one column per side; a Stereo port takes two rows (`rows`). The
     *  widget straddles the hull border by 5px so `outerJack` (the boundary jack, where cables
     *  from outside land) sits exactly on the border and `innerJack` on the strip's inner edge.
     *  The ONE layout for the open macro: dockMacroPortWidgets(), cable anchoring and hit-testing
     *  read it (docs/macros/ports.md#how-a-port-is-drawn). */
    struct MacroHullPort {
        juce::String nodeUuid;
        bool isInput = false;
        int row = 0;  // first row index within its side
        int rows = 1; // 2 for a Stereo port
        juce::Rectangle<int> widgetBounds;
        juce::Point<int> outerJack;
        juce::Point<int> innerJack;
    };

    /** Tri-state read of a macro's members' bypass (or mute) state (docs/macros/ports.md#bypass-and-mute). See
     *  GraphEditor::MacroToggleState. */
    enum class MacroToggleState { AllOff, AllOn, Mixed };

    /** One raw graph connection crossing a would-be macro's boundary. See
     *  GraphEditor::MacroPortCrossingEdge. */
    struct MacroPortCrossingEdge {
        juce::AudioProcessorGraph::NodeID externalNodeId;
        int externalRawChannel = 0;
        int internalRawChannel = 0;
        int legIndex = 0;
    };

    /** Every crossing connection landing on the SAME (internal node, direction, visible jack) —
     *  the de-duplication key a crossing plan groups edges by. See
     *  GraphEditor::MacroPortCrossingGroup for the full field-by-field contract. */
    struct MacroPortCrossingGroup {
        juce::AudioProcessorGraph::NodeID internalNodeId;
        juce::String internalUuid;
        bool isInput = false;
        bool isMidi = false;
        int visibleJack = -1;
        int headRawChannel = 0;
        MacroPortShape shape = MacroPortShape::Mono;
        int voiceCount = 1;
        std::vector<MacroPortCrossingEdge> edges;
    };

    // ---- Grouping / membership / collapse (docs/macros/macros.md) -------------------------------------
    //
    // A Macro is a named, coloured, collapsible container: membership plus presentation, no
    // graph change. Groups units that share one container, nesting the new macro under it.
    // Membership is by node UUID, so it survives save/load and undo/redo exactly like everything
    // else in synth::MacroSet. Collapsed-macro selection/drag/delete are deliberately NOT a
    // parallel mechanism: selecting a macro selects its members in the ordinary SelectionModel, so
    // beginSelectionDrag/dragSelectionBy/finalizeSelectionDrag and deleteSelection all just work,
    // unchanged, on a collapsed macro's members exactly as on any other multi-selection.

    juce::String groupSelectionIntoMacro(bool autoCreatePorts = false);
    juce::String addMacroForMembers(const std::vector<juce::String>& memberUuids, const juce::String& name,
                                    juce::Point<int> origin);
    /** One collapsed macro `name` over fresh `memberUuids` (one shared container) wearing `face`, crossing cables
     *  spliced through ports; no undo record of its own. Empty when the members cannot be grouped. */
    juce::String addCustomModule(const juce::String& name, const std::vector<juce::String>& memberUuids,
                                 const synth::MacroFace& face);
    /** Quick controls: shows `face` on macro `macroId`'s folded card, folding it when open; with an empty id first
     * groups `memberUuids` (one is enough) into a macro `name`. No undo record and no fold motion of its own: run it
     * inside AppUndoManager::runAsRestore. False when nothing was changed. */
    bool applyQuickControls(const juce::String& macroId, const juce::String& name,
                            const std::vector<juce::String>& memberUuids, const synth::MacroFace& face);
    bool selectionHasCrossingMacroCable() const;
    void ungroupSelection();
    /** `recordUndo=false`: runs the `doAdd` mutation directly, with no
     *  `recordGraphAndMacroChange` transaction of its own — for a caller (GraphEditor's Cmd/Ctrl-
     *  drag reparent finalize) that already opened one around a bigger gesture (position + this
     *  membership change + port splicing) and needs all of it in ONE undo step. Every existing
     *  caller keeps the default and stays byte-identical. */
    void addSelectionToMacro(const juce::String& macroId, const std::vector<juce::String>& memberUuids,
                             bool recordUndo = true);
    /** `recordUndo=false`: see addSelectionToMacro's doc comment above — same deal, mirrored. */
    void removeSelectionFromMacro(const juce::String& macroId, const std::vector<juce::String>& memberUuids,
                                  bool recordUndo = true);
    void removeNodeFromMacro(juce::AudioProcessorGraph::NodeID nodeId);
    void toggleSelectionMacrosCollapsed();
    /** Cmd+Ctrl+G: folds every selected macro (or, when all are folded, expands them) and, with
     *  setPackMacrosOnCollapse on, packs the folded cards into a grid. ONE undo step. */
    void foldAndPackSelectionMacros();
    /** Preference "packMacrosOnCollapse" (on by default): whether foldAndPackSelectionMacros also packs the cards. */
    void setPackMacrosOnCollapse(bool enabled) noexcept { packMacrosOnCollapse_ = enabled; }
    bool getPackMacrosOnCollapse() const noexcept { return packMacrosOnCollapse_; }
    /** Preference "tidyCanvasOnPack" (on by default; only matters while packing is on): after packing, the whole canvas
     *  is Auto Arranged so the space the macros left closes up. */
    void setTidyCanvasOnPack(bool enabled) noexcept { tidyCanvasOnPack_ = enabled; }
    bool getTidyCanvasOnPack() const noexcept { return tidyCanvasOnPack_; }
    /** Installed by GraphEditor: the Auto Arrange pass without its own undo record (it joins the caller's step). */
    std::function<void()> arrangeCanvasHook;
    void groupOrToggleSelectionMacros();
    void selectMacro(const juce::String& macroId, bool additive);
    bool isMacroSelected(const juce::String& macroId) const;
    /** The macros the selection is exactly now (nested ones that select the same nodes too). */
    std::vector<juce::String> selectedMacroIds() const;
    /** The name of the one top-level macro the selection is exactly, or empty when it is not exactly one macro. */
    juce::String soleSelectedMacroName() const;
    /** After an undo or redo step: selects a macro from `before` again when the step changed its members and it no
     *  longer reads as selected. */
    void restoreSelectedMacro(const std::vector<juce::String>& before);
    /** True when every member of the macro is selected, whatever else is too (several macros can be selected at once).
     */
    bool isMacroInSelection(const juce::String& macroId) const;
    /** Shift-click: adds the macro's members to the selection, or removes them when it is already all selected. */
    void toggleMacroInSelection(const juce::String& macroId);
    /** A Cmd press on a name chip, neither a click nor a drag yet; empty drops it. */
    void holdChipPress(const juce::String& macroId) { heldChipPress_ = macroId; }
    const juce::String& heldChipPress() const noexcept { return heldChipPress_; }
    /** The node ids selecting the macro selects: its members, nested macros' too. Empty for an unknown macro. */
    std::vector<juce::AudioProcessorGraph::NodeID> macroSelectionIds(const juce::String& macroId) const;
    const synth::Macro* macroForNode(juce::AudioProcessorGraph::NodeID nodeId) const;
    void setMacroCollapsed(const juce::String& macroId, bool collapsed);

    // ---- Macro fold: modules fly into the closed card and out of it (MacroGroupControllerFold.cpp) ----
    /** What an undo, redo or multi-macro toggle needs to animate the macros whose collapsed state it flips: one
     *  entry per visible macro, taken BEFORE the change. Null (and free) when nothing would animate. */
    struct FoldSnapshot;
    std::shared_ptr<const FoldSnapshot> snapshotFoldState();
    /** After the change: folds every macro in `before` whose collapsed state changed, all in one animation. */
    void foldChangedMacros(const std::shared_ptr<const FoldSnapshot>& before);
    /** The border `macroId` would have if it were open, whatever its flag says (a fold of a macro that was just
     *  created, or is being redone, starts from it). */
    juce::Rectangle<int> macroOpenHullBounds(const juce::String& macroId) const;
    /** Where `macroId`'s card stands when it folds now: at the top-left of what its border wraps, card-sized. */
    juce::Rectangle<int> foldedCardBounds(const juce::String& macroId);

    void renameMacro(const juce::String& macroId, const juce::String& newName);

    /** Installed by the app when renaming a macro may also have to rename a LINKED track, so both halves land in ONE
     * undo step. Called by renameMacro INSTEAD of its own recordGraphAndMacroChange, with the macro id, the new
     * name, and the rename mutation to run inside whatever transaction the hook opens; returning false (nothing
     * linked) leaves renameMacro to record exactly as it always has. Unset by default -- a standalone editor and
     * every test keep today's behaviour with no wiring at all
     * (see docs/mixer/mixer.md#channels-follow-audio-not-tracks). */
    std::function<bool(const juce::String& macroId, const juce::String& newName,
                       const std::function<void()>& renameMutation)>
        recordMacroRenameHook;
    /** Fired once when the user groups a selection into a new macro. Unset by default. */
    std::function<void()> onMacroCreated;
    /** Called once when the macro card's colour picker opens. Returns a function that writes a colour onto the
     *  track that owns the macro, with no undo step (the picker calls it on every preview frame and to put the
     *  original back), or an empty function when no track plays the macro. Unset by default. */
    std::function<std::function<void(juce::Colour)>(const juce::String& macroId)> makeMacroColourMirror;
    /** Fired by setMacroColour INSTEAD of its own recordGraphAndMacroChange when set, so the owning track's colour
     *  lands in the SAME undo transaction. Takes the macro id, the colour and the recolour mutation to run inside the
     *  transaction the hook opens; returning false (no track plays the macro) leaves setMacroColour to record as it
     *  always has. Unset by default. */
    std::function<bool(const juce::String& macroId, juce::Colour colour, const std::function<void()>& recolourMutation)>
        recordMacroColourHook;
    void setMacroColour(const juce::String& macroId, juce::Colour colour);
    /** The same colour on the card and on the track that mirrors it, recording no undo step. */
    void showMacroColour(const juce::String& macroId, juce::Colour colour);
    /** Sets or clears a macro's face as one undo step; a write that changes nothing records nothing. */
    void setMacroFace(const juce::String& macroId, synth::MacroFaceRef face, bool recordUndo = true);
    /** Shows `face` on a faceless folded macro without writing anything (nullopt takes it down again); the next
     *  setMacroFace makes room from the plain card's footprint. */
    void previewMacroFace(const juce::String& macroId, synth::MacroFaceRef face);
    /** Drops every folded face bound to one of `doomed`; call before those nodes are removed. */
    void dropFacesBoundTo(const std::vector<juce::AudioProcessorGraph::NodeID>& doomed);
    /** A macro's colour was written straight at the MacroSet (a live picker frame, a track mirror, a restore): re-syncs
     *  and repaints every card so the canvas wears it on that frame. */
    void refreshCardColours();
    /** Fired by refreshCardColours(): the mixer strips coloured by a macro re-read it. Unset by default. */
    std::function<void()> onMacroColourShown;
    int getCardColourRefreshesForTest() const noexcept { return cardColourRefreshes_; }
    /** Binds the colour glide to the canvas `owner` (once, by GraphEditor's first card sync); until then, and with no
     *  undo manager, every colour is drawn at rest. */
    void bindColourGlide(juce::Component& owner, AppUndoManager* undo, std::function<void()> onDirty);
    /** The macro's colour / a port's jack colour as drawn now, easing after an undo or a pick (MacroColourGlide.h). */
    juce::Colour drawnMacroColour(const juce::String& macroId, juce::Colour resting) const;
    juce::Colour drawnPortColour(const juce::String& macroId, const juce::String& portUuid, juce::Colour resting) const;
    synth::ui::MacroColourGlide* getColourGlide() noexcept { return colourGlide_.get(); }
    void deleteMacroAndMembers(const juce::String& macroId);
    /** The canvas menu's Delete Macro: `onDeleteMacrosRequested` gets first refusal, else deleteMacroAndMembers. */
    void requestDeleteMacro(const juce::String& macroId);
    /** The user's delete of the selection (Delete / Backspace, Cut, the multi-select menu): when whole macros are in
     *  the selection `onDeleteMacrosRequested` gets first refusal, else the ordinary deleteSelection. Together with
     *  requestDeleteMacro, the one decision every route that deletes a macro goes through. */
    void requestDeleteSelection();
    /** Called with the macros being deleted (outermost only) and whether they are the whole selection (the Delete
     *  key) or one macro on its own (the menu). Returns true when it took the delete over (a macro a track plays asks
     *  about the track, then deletes). Unset by default. */
    std::function<bool(const std::vector<juce::String>& macroIds, bool wholeSelection)> onDeleteMacrosRequested;
    std::vector<MacroMemberPreview> macroMemberPreviews(const juce::String& macroId) const;
    /** The member uuids each preview stands for (a module's own; a nested macro's descendants): what ties a preview to
     *  the controls of the macro's face (MacroCardComponent::faceMemberBoxes). */
    std::vector<std::set<juce::String>> macroPreviewUuids(const std::vector<MacroMemberPreview>& previews) const;
    juce::StringArray macroMemberNames(const juce::String& macroId) const;

    // ---- Bypass/mute fan-out (docs/macros/ports.md#bypass-and-mute) ---------------------------------------

    MacroToggleState macroBypassState(const juce::String& macroId) const;
    MacroToggleState macroMuteState(const juce::String& macroId) const;
    void setMacroBypassed(const juce::String& macroId, bool bypassed);
    void setMacroMuted(const juce::String& macroId, bool muted);
    void toggleMacroBypassed(const juce::String& macroId);
    void toggleMacroMuted(const juce::String& macroId);

    // ---- Geometry / hit-testing / card jacks (docs/macros/ports.md#cable-rendering-across-the-boundary)
    // -----------------------

    juce::Rectangle<int> macroHullBounds(const juce::String& macroId) const;
    /** What a nested macro takes up inside its parent, shown or not: its border while open, its card while folded. */
    juce::Rectangle<int> macroFootprint(const juce::String& macroId) const;
    /** The union of `macroId`'s direct non-port members and its nested macros' footprints (what its border wraps). */
    juce::Rectangle<int> macroContentBounds(const juce::String& macroId) const;
    /** Reparent-drag border freeze: snapshots the live hull of `draggedNodeId`'s macro and ancestors. */
    void freezeHullsForDrag(juce::AudioProcessorGraph::NodeID draggedNodeId);
    void clearFrozenDragHulls();
    bool hasFrozenDragHulls() const;
    /** The frozen hull of `macroId`, empty when none is held. */
    juce::Rectangle<int> frozenDragHull(const juce::String& macroId) const;
    /** Rect source for the chip, collapse button, '+'/'-' and hull hit tests; unset means the live hull. */
    void setPaintedHullProvider(std::function<juce::Rectangle<int>(const juce::String&)> provider) {
        paintedHullProvider_ = std::move(provider);
    }
    /** Pictures every open macro border except those in `skip`; the call it returns glides each one that moved since
     *  to its live bounds. Unset: borders follow their cards at once. */
    using BorderGlideHook = std::function<std::function<void()>(const std::set<juce::String>& skip)>;
    void setBorderGlideHook(BorderGlideHook hook) { borderGlideHook_ = std::move(hook); }

    // ---- Making room when something grows (docs/layout/layout.md#making-room-when-something-grows) ----

    /** The sibling layout units at ONE nesting level (`containerMacroId` empty = the top level). Keys are
     *  "n:<nodeUid>" / "m:<macroId>". Hidden members of a collapsed macro are never units. */
    std::vector<synth::LayoutUtil::LayoutUnit> buildLayoutUnits(const juce::String& containerMacroId) const;
    /** Translates one unit rigidly, geometry final on return. Does not refresh the canvas. */
    void moveUnitBy(const juce::String& key, juce::Point<int> delta);
    /** Pushes every neighbour clear of `growerKey`, then repeats one level up. Call it INSIDE the undo record of
     *  whatever grew the unit; it opens none of its own. `previousFootprint`, when given, is the rect the grower
     *  occupied before it grew (an expanding macro's folded card): neighbours on one side of it are pushed away from
     *  that side. */
    void makeRoomFor(const juce::String& growerKey, juce::Rectangle<int> previousFootprint = {},
                     juce::Rectangle<int> grewFrom = {});
    /** makeRoomFor for each grower in order, as one refresh and one glide. Same undo-record rule. */
    void makeRoomForAll(const std::vector<juce::String>& growerKeys);
    /** While deferred, makeRoomFor only remembers its grower; takeDeferredMakeRoom() hands the list back. */
    void setMakeRoomDeferred(bool deferred) noexcept { makeRoomDeferred_ = deferred; }
    std::vector<juce::String> takeDeferredMakeRoom() { return std::exchange(deferredMakeRoom_, {}); }
    /** The other half of makeRoomFor: walks `macroId`'s recorded pushes newest-first and moves each neighbour back
     *  by its delta when the user has not moved it since AND its home spot is clear of every other unit at that level
     *  (the collapsed card included). Clears the record (`keepBlocked`: except pushes that only lacked room, for a
     * macro that stays open). Call it inside the undo record of whatever shrank the macro (collapse, port delete); it
     * opens none of its own. */
    void returnDisplacedNeighbours(const juce::String& macroId, bool keepBlocked = false);
    /** A card changed size in place (Macros knob count, Scope/Response/envelope-graph fold, port count, ...). First
     *  offers the neighbours this card pushed aside earlier their way back (a home the card's new rect still covers
     *  stays blocked and keeps its record), then pushes whatever the new rect covers via makeRoomFor. A shrink
     *  therefore returns neighbours and a grow pushes them, repeatably. Call it inside the undo record of whatever
     *  resized the card; it opens none of its own. Loose and macro-member cards share it. */
    void reflowForResizedModule(juce::AudioProcessorGraph::NodeID nodeId);
    /** The size a card had when the canvas last settled it (its first layout, then each reflowForResizedModule), so a
     *  resize pushes only the cards its own growth newly covers and leaves crowding that was already there. */
    void noteModuleSize(juce::AudioProcessorGraph::NodeID nodeId, juce::Point<int> size);
    /** Drops the pushes remembered for every module card. Called where a card's "home" stops meaning anything: an
     *  undo/redo restore, Auto Arrange, a project load or any other graph replacement. */
    void clearModuleDisplacements() {
        moduleDisplaced_.clear();
        insertGap_.forget();
    }
    /** Drops the pushes remembered for one module card (it was deleted). */
    void forgetModuleDisplacements(juce::AudioProcessorGraph::NodeID nodeId);
    /** One card of the canvas (a module's or a folded macro's) and where it stands. */
    struct CardPlace {
        juce::Component::SafePointer<juce::Component> card;
        juce::Rectangle<int> bounds;
    };
    std::vector<CardPlace> cardPlaces() const;
    /** Where every card would stand once the card of unit `growerKey`, now at the size it is being previewed at, is
     *  released there; `before` is the rect it grew from. Writes nothing (MacroGroupControllerPreview.cpp). */
    std::vector<CardPlace> planRoomFor(const juce::String& growerKey, juce::Rectangle<int> before);
    /** Moves cards on the canvas only: no node's saved place changes. */
    void showCardsAt(const std::vector<CardPlace>& places);
    /** Where a macro previewing a face stood as a plain card; nullopt when it previews none. */
    std::optional<juce::Rectangle<int>> facePreviewedFrom(const juce::String& macroId) const;
    /** Adds pushes the card `growerKey` caused by landing between others, as if its own growth had made them, so
     *  deleting or shrinking it offers them their way back. Call inside the landing's undo record. */
    void notePushesBy(const juce::String& growerKey, const std::vector<synth::Macro::DisplacedNeighbour>& records);
    /** The canvas refresh after moveUnitBy calls (macro cards, port widgets, output dock, repaint). */
    void refreshAfterUnitMoves();
    /** The gap a module dragged between cards opens
     * (docs/layout/layout.md#making-room-for-a-module-dropped-between-others). */
    InsertGap& insertGap() noexcept { return insertGap_; }

    // ---- Reflow around a delete (MacroGroupControllerDeleteReflow.cpp) ----
    /** Where a deleted card stood inside an open macro, and the neighbours it had pushed aside. */
    struct DeleteReflow {
        std::vector<std::pair<juce::String, juce::Rectangle<int>>> slots; // {macro id, the card's rect}
        std::vector<synth::Macro::DisplacedNeighbour> pushed;
    };
    /** Call BEFORE the cards in `ids` are removed; takes their push records out of the controller. */
    DeleteReflow captureDeleteReflow(const std::vector<juce::AudioProcessorGraph::NodeID>& ids);
    /** Call AFTER the removal and updateComponents(), inside the delete's undo record; opens none of its own. */
    void applyDeleteReflow(const DeleteReflow& reflow);
    /** Inside an open CardGlideAnimator::Scope, after updateComponents(): each {original, copy} node pair's card, and
     *  the copy's macro card, comes out of the original's place instead of appearing (and goes back into it on undo).
     *  Returns the {original, copy} macro id pairs so the caller can glide the copy's border from the original's. */
    std::vector<std::pair<juce::String, juce::String>> glideCopiesOutOfOriginals(
        const std::vector<std::pair<juce::AudioProcessorGraph::NodeID, juce::AudioProcessorGraph::NodeID>>& nodes);
    /** True when `nodeId` is an ordinary (non-port) member of an open macro. */
    bool isMemberOfOpenMacro(juce::AudioProcessorGraph::NodeID nodeId) const;
    /** The smallest top-left a member card of an open macro may take: its hull then stays on the canvas, so the drop
     *  never has to slide the macro to keep it there. */
    static juce::Point<int> memberCardFloor();

    /** What a module being PLACED must keep clear of, as boxes for LayoutUtil::findFreeSlot: every visible module,
     *  every collapsed card and every open hull, flattened across nesting levels, except `excludeNodes` themselves,
     *  every macro that contains them (their own hull and its ancestors), the collapsed macros a drag of them carries,
     *  and `joinMacroId` with its ancestors (a drop that will join it is meant to land inside). Hidden members of a
     *  collapsed macro never appear: the card stands in for them. Macro boxes carry sentinel ids that no node has. */
    std::vector<synth::LayoutUtil::Box>
    placementBlockers(const std::vector<juce::AudioProcessorGraph::NodeID>& excludeNodes,
                      const juce::String& joinMacroId = {}) const;
    /** `macroHullBounds` above, but with `excludedMemberUuid` (or a child macro's id: its footprint) left out too —
     *  the LEAVE half of a Cmd-drag needs this because the plain hull is a LIVE union of
     *  member bounds, so the member being dragged OUT keeps inflating its own hull and could never
     *  cross back out of it (see macroDragJoinOrLeaveTarget's own comment in the .cpp). Empty under the same
     *  conditions as macroHullBounds (no macro, collapsed, or nothing left to union). */
    juce::Rectangle<int> macroHullBoundsExcluding(const juce::String& macroId,
                                                  const juce::String& excludedMemberUuid) const;
    juce::String macroHullAt(juce::Point<int> canvasPos) const;

    /** The macro membership change a live module or macro drag would make if released now: `leave` is the
     *  macro the dragged node is a member of and would exit, `join` the expanded macro it would
     *  enter, each empty for "none". Both set is a one-gesture transfer. */
    struct MacroDragTargets {
        juce::String leave;
        juce::String join;
        bool isEmpty() const noexcept { return leave.isEmpty() && join.isEmpty(); }
    };

    // ---- Dragging a whole macro into, out of or between open ones
    // (docs/macros/menu-and-membership.md#dropping-a-macro-into-another-or-out-of-its-parent)
    /** The open macro `draggedMacroId` nests into if dropped at `canvasPoint`, empty for none: never itself or a macro
     *  inside it, never its own parent, and never one it would have to leave its parent to reach. */
    juce::String macroNestTargetAt(const juce::String& draggedMacroId, juce::Point<int> canvasPoint) const;
    /** Press on a macro's card or chip: keeps a selection the macro is already part of, else selects just it. */
    void selectMacroForDrag(const juce::String& macroId);
    /** Call at the press of a macro body drag (card or name chip), after the selection is set: holds its parent and
     *  ancestors' borders still. With more than this macro selected it is a group drag (beginGroupDrag) and arms
     * nothing. */
    void beginMacroUnitDrag(const juce::String& draggedMacroId);
    /** The macro being dragged as a unit, empty between gestures. */
    const juce::String& draggedMacroUnit() const noexcept { return draggedMacroUnit_; }
    /** What dropping the dragged macro at `canvasPoint` would do: `leave` is its parent when the point is outside the
     *  parent's border held at press, `join` the open macro it would end up in (empty: the top level when leaving). */
    MacroDragTargets macroUnitDragTargets(const juce::String& draggedMacroId, juce::Point<int> canvasPoint) const;
    /** Each tick of a macro body drag: recomputes leave and join and shows them with the reparent-drag outlines. */
    void updateMacroNestCandidate(const juce::String& draggedMacroId, juce::Point<int> canvasPoint);
    /** The target the macro drag in progress would nest into, empty between gestures. */
    const juce::String& macroNestCandidate() const noexcept { return macroNestCandidate_; }
    /** The parent the macro drag in progress would leave, empty between gestures. */
    const juce::String& macroLeaveCandidate() const noexcept { return macroLeaveCandidate_; }
    /** Call inside the drop's undo record, after the drag's positions are final. Walks the macro out of its parent
     *  (level by level) when leaving, then into the join target, ports spliced at each level. Always ends the drag. */
    void moveDraggedMacroToCandidate(const juce::String& draggedMacroId);
    /** The walk behind moveDraggedMacroToCandidate: out of its parent level by level when `leave` is set (until the
     *  target's chain), then down into `target` one level at a time. True when the macro moved. No undo record. */
    bool moveMacroInto(const juce::String& macroId, const juce::String& leave, const juce::String& target);
    /** Takes `childMacroId` one level up, out of its parent, with that level's ports spliced. False when it has none.
     *  Records no undo step: call inside the caller's record. */
    bool moveMacroOutOfParent(const juce::String& childMacroId);

    // ---- Dragging a group (several selected modules and macros) into, out of or between open macros
    // (docs/macros/menu-and-membership.md#dragging-a-group-into-or-out-of-a-macro; MacroGroupControllerGroupDrop.cpp)
    /** Call at the press of a group drag with the nodes it moves: resolves them into units and holds the border of
     *  every macro that holds one (and its ancestors) still until the drop. A macro unit drag ends it. */
    void beginGroupDrag(const std::vector<juce::AudioProcessorGraph::NodeID>& movingNodes);
    /** Each pointer tick of a group drag: the open macro under `anchor` (the grabbed card's centre, the chip pointer)
     *  becomes the target, outlined like a single drag's join, and the macros the group would leave like its leave. */
    void updateGroupDropCandidate(juce::Point<int> anchor);
    /** The deepest open border under `anchor` a group drop would end in: never a dragged macro or one inside it, and
     *  the held border for the macros the group is in. Empty: the top level. */
    juce::String groupDropTargetAt(juce::Point<int> anchor) const;
    /** The macro the group drag in progress ends in, empty between gestures or for the top level. */
    const juce::String& groupDropTarget() const noexcept { return groupDrag_.target; }
    bool isGroupDropLeaving(const juce::String& macroId) const;
    /** The border held at press for `macroId` during a group drag, empty when none is held. */
    juce::Rectangle<int> groupDragHeldHull(const juce::String& macroId) const;
    /** Inside the drop's undo record, positions final: moves every unit into the target (or out to the top level).
     *  Only a drag a pointer tick aimed changes membership (a keyboard nudge never does). Always ends the drag. */
    void applyGroupDrop();
    /** Ends a group drag with no change. */
    void endGroupDrag();
    /** Ends a macro unit drag with no change: clears the outlines and the held borders. */
    void clearMacroNestCandidate();

    /** The ONE query behind the Cmd-drag-across-a-hull gesture (docs/macros/menu-and-membership.md).
     *  `canvasCentre` is the dragged module's own centre, not its top-left. No resolvable uuid:
     *  empty. Not a member of any macro: `join` only, the smallest expanded hull under the centre.
     *  A member of macro X: staying (empty) while the centre is inside X's hull excluding the
     *  dragged member; otherwise `leave` is X and `join` is the smallest OTHER expanded hull under
     *  the centre, if any. Collapsed macros are never a candidate. */
    MacroDragTargets macroDragJoinOrLeaveTarget(juce::AudioProcessorGraph::NodeID draggedNodeId,
                                                juce::Point<int> canvasCentre) const;
    juce::Rectangle<int> macroChipBounds(const juce::String& macroId) const;
    juce::String macroChipAt(juce::Point<int> canvasPos) const;
    juce::Rectangle<int> macroCollapseButtonBounds(const juce::String& macroId) const;
    juce::String macroCollapseButtonAt(juce::Point<int> canvasPos) const;
    MacroCardComponent* getMacroCardForTest(const juce::String& macroId);
    // Non-test-named twin of getMacroCardForTest -- the recolour finder runs on a real user path, not headless.
    MacroCardComponent* getMacroCard(const juce::String& macroId);
    std::vector<MacroCardPort> macroCardPortLayout(const juce::String& macroId) const;
    /** {input strip width, output strip width} of the collapsed card, card-local pixels. Longest port name on the
     *  side plus padding; a side with no ports is the bare minimum. Never depends on zoom. */
    std::pair<int, int> macroCardStripWidths(const juce::String& macroId) const;
    /** {input, output} sidebar strip widths of the OPEN macro (name + padding + room for the inner jack). */
    std::pair<int, int> macroHullStripWidths(const juce::String& macroId) const;
    /** Canvas-space bounds of the '+' / '-' buttons at the foot of an open macro's strips. '-' is empty when
     *  that side has no port or `zoom` (the canvas scale) hides names. Empty for a collapsed macro. */
    juce::Rectangle<int> macroHullAddButtonBounds(const juce::String& macroId, bool isInput) const;
    juce::Rectangle<int> macroHullRemoveButtonBounds(const juce::String& macroId, bool isInput, float zoom) const;
    struct HullPortButtonHit {
        juce::String macroId;
        bool isInput = false;
        bool isAdd = true;
    };
    /** The hull '+' / '-' under `canvasPos`, if any. Same shape as macroCollapseButtonAt. */
    std::optional<HullPortButtonHit> macroHullPortButtonAt(juce::Point<int> canvasPos, float zoom) const;
    /** The kind/shape choice menu behind every '+' (collapsed card and open hull), RETURNED not shown. */
    juce::PopupMenu buildAddPortMenu(const juce::String& macroId, bool isInput);
    /** Deletes the bottom port (highest MacroPort::order) on one side, through deleteMacroPortManually. */
    void deleteBottomMacroPort(const juce::String& macroId, bool isInput);
    /** Every port of an EXPANDED macro, docked as rows inside its hull's sidebars. Empty for a
     *  collapsed macro or one with no ports. */
    std::vector<MacroHullPort> macroHullPortLayout(const juce::String& macroId) const;
    std::optional<MacroCardPort> macroCardPortForPoint(const juce::String& macroId,
                                                       juce::Point<int> cardLocalPos) const;
    MacroPortOwner macroPortOwnerFor(juce::AudioProcessorGraph::NodeID nodeId) const;

    /** Positions every EXPANDED macro's port widgets against macroHullBounds()
     *  (docs/macros/ports.md#how-a-port-is-drawn has the full layout contract). GraphEditorCanvas.cpp/
     *  GraphEditorDragDrop.cpp/GraphEditorSelection.cpp call this directly. */
    void dockMacroPortWidgets();

    // ---- Macro I/O CRUD (docs/macros/ports.md) ----------------------------------------------

    juce::String addMacroPort(const juce::String& macroId, bool isInput, synth::MacroPortKind kind,
                              MacroPortShape shape, int voiceCount, const juce::String& portName);
    void removeMacroPort(const juce::String& macroId, const juce::String& nodeUuid);
    void deleteMacroPortNode(const juce::String& macroId, const juce::String& nodeUuid);
    /** The entry point both manual delete affordances call instead of removeMacroPort/
     *  deleteMacroPortNode directly — see the .cpp for which one it picks and why. */
    void deleteMacroPortManually(const juce::String& macroId, const juce::String& nodeUuid);
    void renameMacroPort(const juce::String& macroId, const juce::String& nodeUuid, const juce::String& newName);
    void moveMacroPortOrder(const juce::String& macroId, const juce::String& nodeUuid, bool moveUp);
    void reorderMacroPortToIndex(const juce::String& macroId, const juce::String& nodeUuid, int newIndexInGroup);
    juce::String changeMacroPortShape(const juce::String& macroId, const juce::String& nodeUuid,
                                      MacroPortShape newShape, int newVoiceCount);
    void changeMacroPortColour(const juce::String& macroId, const juce::String& nodeUuid,
                               std::optional<juce::Colour> newColour);
    /** The port node's shape when it is a stereo pair (Stereo = two jacks, StereoCollapsed = one stereo jack), else
     *  nullopt (a Mono/Poly/MIDI port, or no such node). */
    std::optional<MacroPortShape> stereoPortShape(const juce::String& nodeUuid) const;
    /** Splits a one-jack stereo port into Left/Right jacks, or joins them back: one undo step, both legs kept. */
    void toggleStereoPortSplit(const juce::String& macroId, const juce::String& nodeUuid);

    /** Reused by GraphEditor::promptConfigureMacroIO (stays on GraphEditor — SafePointer-based
     *  async dialog), which calls this directly. */
    std::vector<synth::ui::MacroPortConfigDialog::PortRow> macroPortRowsForDialog(const juce::String& macroId) const;

    /** The "shape from a dropped cable" convenience
     * (docs/macros/ports.md#a-port-shape-is-chosen-at-creation-and-then-fixed). GraphEditorConnections.cpp's
     *  endConnectionDrag calls this directly. */
    void createMacroPortFromDroppedCable(const juce::String& macroId, bool newPortIsInput, bool isMidi,
                                         juce::AudioProcessorGraph::NodeID otherNodeId, int otherVisibleJack);

    /** What a cable dragged from jack `otherJack` of `otherNode` would do if released at `screenPos` over a folded
     *  macro's card. `portJack` is the port node's jack (`existingPort`), `portUuid` the port that takes or already
     *  carries the cable. */
    struct CardCableDrop {
        enum class Kind { existingPort, alreadyLinked, newPort, refused };
        MacroCardComponent* card = nullptr;
        juce::String macroId;
        Kind kind = Kind::refused;
        bool portIsInput = false;
        juce::String portUuid;
        int visibleJack = -1;
        juce::AudioProcessorGraph::NodeID portNodeId;
    };
    /** The one answer the cable drag's hint and its drop both act on; nullopt when no folded card is under the point.
     */
    std::optional<CardCableDrop> cardCableDropAt(juce::Point<int> screenPos,
                                                 juce::AudioProcessorGraph::NodeID otherNode, int otherJack,
                                                 bool dragFromInput, bool isMidi);

    /** A cable was dropped on an EXISTING port's jack and that port has nothing behind it yet (a port made from a
     *  dropped cable wires no interior): joins the port to the macro's own module it was made for, the first ordinary
     *  member with a free matching jack (the head of the chain for an input, the tail for an output). A two-jack Stereo
     *  port gets both legs. Does nothing when the port already has an inner cable or no member fits. Runs inside the
     *  caller's undo step (docs/macros/ports.md#how-a-port-is-drawn). */
    bool connectEmptyPortInterior(const juce::String& macroId, juce::AudioProcessorGraph::NodeID portNodeId);

    // ---- Auto-create-ports-on-group (docs/macros/auto-ports.md#auto-creating-ports-when-grouping) ----

    /** The crossing plan a would-be macro's members (by NodeID) would need on creation. */
    std::vector<MacroPortCrossingGroup>
    buildMacroPortCrossingPlan(const std::vector<juce::AudioProcessorGraph::NodeID>& memberNodeIds) const;
    std::vector<MacroPortCrossingGroup> buildMacroPortCrossingPlan(const std::vector<juce::String>& memberUuids) const;
    /** Realises a crossing plan as actual macro ports. */
    void spliceMacroPorts(const juce::String& macroId, const std::vector<MacroPortCrossingGroup>& plan);
    /** The crossing plan for members newly ADDED to `macroId` (the mirror image of
     *  buildMacroPortCrossingPlanForRemovedMembers). */
    std::vector<MacroPortCrossingGroup>
    buildMacroPortCrossingPlanForNewMembers(const juce::String& macroId,
                                            const std::vector<juce::String>& addedUuids) const;
    /** Which of `macroId`'s existing ports become interior (no longer cross the boundary) once
     *  `addedUuids` join. */
    std::vector<juce::String> macroPortsThatBecomeInteriorOnAdd(const juce::String& macroId,
                                                                const std::vector<juce::String>& addedUuids) const;
    /** The crossing plan for `removedUuids` leaving the macro `macroId` —
     *  removeSelectionFromMacro()'s auto-port counterpart. Computed off the REMAINING ordinary
     *  members (existing members minus `removedUuids`, minus this macro's own ports) as the
     *  "inside" set, so an edge to a departing member now reads as a genuine crossing; then filtered
     *  to keep only edges whose external endpoint is actually one of `removedUuids`. Empty if
     *  `macroId` doesn't resolve. */
    std::vector<MacroPortCrossingGroup>
    buildMacroPortCrossingPlanForRemovedMembers(const juce::String& macroId,
                                                const std::vector<juce::String>& removedUuids) const;
    /** The remove-side mirror of macroPortsThatBecomeInteriorOnAdd above — which of
     *  `macroId`'s EXISTING ports become obsolete once `removedUuids` leave. See the .cpp. */
    std::vector<juce::String> macroPortsThatBecomeObsoleteOnRemove(const juce::String& macroId,
                                                                   const std::vector<juce::String>& removedUuids) const;
    /** Splices ONE port node back out of its macro, reconnecting the cable it proxied. */
    void spliceOutMacroPort(synth::Macro& macro, const juce::String& portNodeUuid);

    // ---- Auto-create-port-on-drag / auto-delete-on-last-cable (docs/macros/auto-ports.md#ports-on-a-cable-drag)
    // ----

    /** True if `nodeId` resolves to a live macro member that itself fronts one of that macro's
     *  ports. GraphEditorCables.cpp/Commands.cpp call this directly. */
    bool nodeIsMacroPort(juce::AudioProcessorGraph::NodeID nodeId) const;

    /** The endpoint-needs-a-port rule applied to a completed cable-drag.
     *  GraphEditorConnections.cpp calls this directly. */
    bool maybeAutoCreateMacroPortsForDrag(juce::AudioProcessorGraph::NodeID srcId, int srcJack,
                                          juce::AudioProcessorGraph::NodeID dstId, int dstJack, bool isMidi,
                                          bool recordUndo = true);

    /** The auto-delete half of cable-drag auto-ports: after a mutation removes a connection that may have touched a
     *  macro port, call this on every node the mutation touched.
     *  GraphEditorCables.cpp/Commands.cpp/Selection.cpp call this directly. */
    void autoDeleteOrphanedMacroPort(juce::AudioProcessorGraph::NodeID nodeId);

    /** The auto-delete-orphaned-port scan's candidate list for a BATCH node deletion.
     *  GraphEditorCommands.cpp/Selection.cpp call this directly. */
    std::vector<juce::AudioProcessorGraph::NodeID>
    macroPortDeletionNeighbors(const std::vector<juce::AudioProcessorGraph::NodeID>& deletedIds) const;

    /** Call alongside autoDeleteOrphanedMacroPort() for every id macroPortDeletionNeighbors()
     *  returned. No-op unless `nodeId` is an orphaned hidden Attenuverter; see the .cpp.
     *  GraphEditorCommands.cpp/Selection.cpp call this directly. */
    void autoDeleteOrphanedAttenuverter(juce::AudioProcessorGraph::NodeID nodeId);

    /** Splices out every macro port in `candidates` (and any port a splice strands) that has nothing
     *  left on one side, dissolving macros that end up empty. `ignorePreference` runs it with the
     *  auto-delete-ports preference off too (an explicit removal the person asked for). Call inside
     *  the caller's undo step, then updateComponents(). */
    void sweepOneSidedMacroPorts(std::vector<juce::AudioProcessorGraph::NodeID> candidates,
                                 bool ignorePreference = false);

    // ---- Programmatic connections (docs/macros/auto-ports.md#programmatic-connections) ----

    /** Runs `mutation` with auto-ports applied; no undo of its own, call updateComponents() after. */
    bool applyProgrammaticConnectionChange(bool autoCreatePorts, const std::function<bool()>& mutation);

    /** Moves the Channel Strip `stripUuid`'s Master-bound edges (both legs) behind ONE outlet of the strip's macro,
     *  so a track's sound visibly leaves through the card's output port: a single stereo jack, or two jacks when
     *  `splitJacks` (the "Split Left/Right jacks" preference). Sweeps a preset's captured one-sided outlet of the
     *  strip first; sends and strip -> bus edges stay plain. No-op when the strip is in no macro. No undo of its
     *  own: call inside the caller's undo transaction, before updateComponents()
     *  (docs/macros/auto-ports.md#track-outputs). */
    void routeStripOutputThroughMacroPort(const juce::String& stripUuid, bool splitJacks);

    // ---- General-purpose node-uuid plumbing --------------------------------------------------
    //
    // These two are general graph-uuid lookups, not macro-specific state — they happen to have
    // lived in the macro geometry file since before this split and are kept here rather than
    // invented a new home for. GraphEditorCables.cpp/Channels.cpp/Connections.cpp call both
    // directly.

    /** The persistent "uuid" node property for `nodeId`, or empty if none. */
    juce::String nodeUuidFor(juce::AudioProcessorGraph::NodeID nodeId) const;
    /** The NodeID currently backing `memberUuid`, or an invalid NodeID if none does. */
    juce::AudioProcessorGraph::NodeID resolveMemberNodeId(const juce::String& memberUuid) const;

    /** The rectangle to anchor a collapsed macro's boundary cables against.
     *  GraphEditorCables.cpp's rebuildVisibleCables() calls this directly. */
    juce::Rectangle<int> macroCableAnchorBounds(const synth::Macro& macro) const;
    /** Where a port node of a FOLDED macro is drawn: its dot on the macro's card, in canvas coordinates. Null when the
     *  node is no port of a visible folded card. `visibleJack` picks the row of a two-jack Stereo port. Read by a cable
     *  dragged out of the dot and by the port panel's preview, so both start where the card draws the jack. */
    std::optional<juce::Point<float>> collapsedCardJackAnchor(juce::AudioProcessorGraph::NodeID node, int visibleJack,
                                                              bool isInput) const;

    /** True if at least one of `macroId`'s members has a "muted" parameter. PUBLIC (not
     *  internal-only, despite matching GraphEditor's original private visibility): C++ access
     *  control is per-class, so GraphEditorMacroPrompts.cpp's buildMacroMenu() — a GraphEditor
     *  member, i.e. a different class — reaches this from outside, and a private member here
     *  would refuse that call. */
    bool macroHasMuteEligibleMember(const juce::String& macroId) const;

private:
    void routeFreshEdgesThroughMacroPorts(std::set<juce::AudioProcessorGraph::Connection> fresh,
                                          MacroPortShape stereoShape = MacroPortShape::Stereo);
    GraphCanvasHost& host_;
    int cardColourRefreshes_ = 0;
    std::unique_ptr<synth::ui::MacroColourGlide> colourGlide_; // null until bound
    InsertGap insertGap_{host_, *this};
    JUCE_DECLARE_WEAK_REFERENCEABLE(MacroGroupController)

    juce::Rectangle<int> paintedHullBounds(const juce::String& macroId) const;
    std::function<juce::Rectangle<int>(const juce::String&)> paintedHullProvider_;
    BorderGlideHook borderGlideHook_;
    std::function<void()> beginNeighbourBorderGlide(const juce::String& macroId);
    std::map<juce::String, juce::Rectangle<int>> frozenDragHulls_;
    juce::AudioProcessorGraph::NodeID frozenDragNode_;
    bool makeRoomDeferred_ = false;
    std::vector<juce::String> deferredMakeRoom_;
    juce::String macroNestCandidate_;
    juce::String macroLeaveCandidate_;
    juce::String draggedMacroUnit_;
    juce::String heldChipPress_;
    struct GroupDragUnit {
        juce::String macroId; // a whole macro, or empty for a loose node
        juce::String uuid;    // a loose node's uuid
        juce::String container;
    };
    struct GroupDrag {
        bool active = false;
        bool aimed = false; // a pointer tick computed the target
        std::vector<GroupDragUnit> units;
        std::map<juce::String, juce::Rectangle<int>> held;
        juce::String target;
        juce::String shownJoin;
        std::vector<juce::String> leaving;
    } groupDrag_;

    // A previewing macro's plain-card rectangle: what its first face write grew from.
    std::map<juce::String, juce::Rectangle<int>> previewFrom_;
    struct NodePlace {
        juce::AudioProcessorGraph::NodeID id;
        juce::var x, y;
    };
    std::vector<NodePlace> nodePlaces() const;
    void putNodesBack(const std::vector<NodePlace>& nodes);
    bool planning_ = false; // planRoomFor runs: the moves are read and taken back
    void settleFaceRoom(const juce::String& macroId, juce::Rectangle<int> before);

    // The shared return walk behind returnDisplacedNeighbours and reflowForResizedModule: offers each record (newest
    // first, repeated until a pass returns nothing) its way back and answers the ones that could not go, in push
    // order. `movedAny` is set when at least one neighbour moved.
    using DisplacedRecords = std::vector<synth::Macro::DisplacedNeighbour>;
    DisplacedRecords returnRecordedNeighbours(const DisplacedRecords& records, bool& movedAny);
    // The top-left of layout unit `key` as buildLayoutUnits draws it (hull open, card folded); nullopt when absent.
    std::optional<juce::Point<int>> layoutUnitTopLeft(const juce::String& key) const;
    // `unitKey` went from `from` to `to` without the user moving it: every other push record that left it at `from`
    // now names `to`, so it still counts as untouched when that record's pusher shrinks.
    void retargetPushRecords(const juce::String& unitKey, juce::Point<int> from, juce::Point<int> to);
    // Returns, together, what every macro of a multi-macro fold pushed aside (see deferredReturns_).
    void returnDeferredNeighbours();
    void closeGapAt(const juce::String& macroId, juce::Rectangle<int> slot);
    // Transient (never saved, not part of any snapshot): what a module card's growth pushed aside, keyed by the
    // grower's "n:<nodeUid>". The macro counterpart lives on synth::Macro::displaced.
    std::map<juce::String, DisplacedRecords> moduleDisplaced_;
    std::map<juce::String, juce::Point<int>> moduleSizes_; // see noteModuleSize

    // ---- Internal-only helpers (no cross-file caller outside this class; original visibility
    // on GraphEditor was private and stays private here) ----
    void applyMacroCollapsed(const juce::String& macroId, bool collapsed);
    juce::String groupNodes(const std::vector<juce::AudioProcessorGraph::NodeID>& ids, const juce::String& name,
                            synth::MacroFaceRef face, bool autoCreatePorts);
    // True while a multi-macro toggle runs: its folds start together, after the last macro has changed.
    bool batchingFolds_ = false;
    // What the macros of a multi-macro fold pushed aside, held until the last of them has folded.
    DisplacedRecords deferredReturns_;
    bool packMacrosOnCollapse_ = true;
    bool tidyCanvasOnPack_ = true;
    // The macros a selection folds or expands, and whether any of them is open (MacroGroupControllerFoldPack.cpp).
    std::set<juce::String> selectionFoldTargets(bool& anyExpanded) const;
    // Moves the folded top-level cards of `ids` into a tidy grid (MacroPackLayout.h).
    void packCollapsedCards(const std::set<juce::String>& ids);
    // Shifts an expanded macro's members (and carried collapsed cards) so its hull lies within canvas x,y >= 0.
    // Returns the translation applied (zero when the hull already fitted).
    juce::Point<int> nudgeHullIntoCanvas(const juce::String& macroId);
    // Right after a collapse seeded the card: undoes the expand's canvas nudge (card and hidden members, rigidly) when
    // the members are still where the nudge left them and the original spot is clear. Clears the expand record.
    void restoreCardAfterCollapse(const juce::String& macroId);
    // The light refresh after units moved without any node appearing or vanishing (no component reconcile).
    void refreshAfterMove();
    // makeRoomFor's passes and its closing refresh (MacroGroupControllerDisplacement.cpp).
    bool displaceForGrower(const juce::String& growerKey, juce::Rectangle<int> previousFootprint,
                           juce::Rectangle<int> grewFrom, std::vector<juce::String>& walked);
    void finishMakeRoom(bool movedAny);
    juce::String macroHullAtExcluding(juce::Point<int> canvasPos, const juce::String& excludedMacroId) const;
    std::vector<juce::AudioProcessorGraph::NodeID> resolvedMacroMemberModuleNodes(const juce::String& macroId) const;
    static juce::String macroPortNodeTypeName(bool isInput, synth::MacroPortKind kind);
    static juce::String defaultMacroPortName(bool isInput, synth::MacroPortKind kind);
    static int nextMacroPortOrder(const synth::Macro& macro, bool isInput);
    static juce::String autoMacroPortName(ModuleBase* internalMb, bool isInput, int visibleJack, bool isMidi);
    juce::AudioProcessorGraph::NodeID mintMacroPortForAutoCreate(const juce::String& macroId, bool isInput, bool isMidi,
                                                                 juce::AudioProcessorGraph::NodeID internalNodeId,
                                                                 int internalVisibleJack);
    /** The macro's existing port (an input when `portIsInput`, else an output; same kind) already cabled to jack
     *  `visibleJack` of `otherId`, or an invalid NodeID. An output port is fed by `otherId`, an input port feeds it
     * (reversed when `otherOutside`). A second cable from/to the same jack reuses the port instead of minting another
     * one. */
    juce::AudioProcessorGraph::NodeID existingPortLinkedTo(const juce::String& macroId, bool portIsInput,
                                                           juce::AudioProcessorGraph::NodeID otherId, int visibleJack,
                                                           bool isMidi, bool otherOutside = false) const;
    /** This macro's port that a cable from `otherNodeId` already reaches through every border between them, or an
     *  invalid NodeID: dropping the same cable on the card again makes nothing new. */
    juce::AudioProcessorGraph::NodeID portAlreadyCarryingDrop(const juce::String& macroId, bool newPortIsInput,
                                                              bool isMidi,
                                                              juce::AudioProcessorGraph::NodeID otherNodeId,
                                                              int otherVisibleJack) const;
    /** Infers a macro port's shape (Mono/StereoCollapsed/Poly) from ONE dragged cable's
     *  own jack fan, instead of always Mono. Returns {shape, voiceCount}. See the .cpp. */
    static std::pair<MacroPortShape, int> inferPortShapeFromCableFan(ModuleBase* otherMb, int otherVisibleJack,
                                                                     bool otherAsInput);
};
