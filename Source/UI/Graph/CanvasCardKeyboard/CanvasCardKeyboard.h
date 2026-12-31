#pragma once

#include "UI/Graph/CardNavigation.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

class AppUndoManager;
class GraphEditor;
class ModuleComponent;
class ShortcutManager;
namespace synth {
class PolarityChip;
namespace ui {
class AllEqsHost;
class EQCardTicks;
class EqClashScan;
class EqCompareSource;
struct MacroController;
} // namespace ui
} // namespace synth

// The canvas's card keys: the arrows select the nearest card in that direction, Alt+arrows move
// the selected card(s) one grid step, Return steps into the selected card. Every key is a
// rebindable Graph action. GraphEditor owns one and hands it every key press first.
class CanvasCardKeyboard {
public:
    CanvasCardKeyboard(GraphEditor& editor, AppUndoManager* undoManager);
    ~CanvasCardKeyboard();

    /** Non-owning; null falls back to the default keys. Message thread. */
    void setShortcutManager(const ShortcutManager* manager) noexcept { shortcuts_ = manager; }
    /** The installed manager, or null. */
    const ShortcutManager* getShortcutManager() const noexcept { return shortcuts_; }

    /** What an EQ card's window compares its channel with; null (no Compare button) until the app gives one. */
    void setEqCompareSource(std::unique_ptr<synth::ui::EqCompareSource> source);
    synth::ui::EqCompareSource* getEqCompareSource() const noexcept { return eqCompare_.get(); }

    /** The All EQs window's whole-song scan; null (no Scan button) until the app gives one. */
    void setEqClashScan(std::unique_ptr<synth::ui::EqClashScan> scan);
    synth::ui::EqClashScan* getEqClashScan() const noexcept { return eqClashScan_.get(); }

    /** What each EQ card compares with. */
    synth::ui::EQCardTicks& getEqCardTicks() const noexcept { return *eqCardTicks_; }
    /** The graph is whole again after an edit: an EQ that is gone loses its ticks, and the All EQs window follows. */
    void graphSettled();
    /** Before another project replaces this one: the All EQs window closes and the cards' ticks go. */
    void closeForAnotherProject();

    /** The one window every EQ opens in. */
    synth::ui::AllEqsHost& getAllEqs() const noexcept { return *allEqs_; }

    /** True when `key` was one of the card actions and was consumed. Keys arriving from a control
     *  inside a card (or the Mod Matrix) are left alone. */
    bool keyPressed(const juce::KeyPress& key);

    /** Selects the nearest visible card in `direction` and pans it into view; with nothing
     *  selected, the first card in step order. False when the canvas has no card. */
    bool selectInDirection(synth::ui::CardDirection direction);

    /** Moves the selected card(s) by `gridSteps` grid cells as one undo step, through the same
     *  finalize a drag uses. False when nothing is selected. */
    bool moveSelectionBy(juce::Point<int> gridSteps);

    /** Moves keyboard focus to the first control of the selected card. False with no selection
     *  or a card that has no control. */
    bool enterSelectedCard();

    /** The card of the one selected module, or null for no selection, several, or a node with no card. */
    ModuleComponent* getSingleSelectedCard() const;

    /** The outermost macro whose members are exactly the selection, or empty. Rename targets it when no single
     *  visible module card is selected. */
    juce::String selectedMacroId() const;

    /** Whether the single selected card (or, failing that, the selected macro) can be renamed / replaced (drives the
     *  command's enablement). */
    bool canRenameSelectedModule() const;
    bool canReplaceSelectedModule() const;

    /** Open the selected card's (or macro's) inline title editor / "Replace with..." picker. False when not allowed. */
    bool renameSelectedModule();

    /** Rename for a timeline row holding the keys: its module's card, or the named group around it. */
    bool renameNode(const juce::String& nodeUuid);
    /** True when Rename can act: on a focused row's node, else on the selection. */
    bool canRename(const juce::String& rowNode) const;
    bool replaceSelectedModule();

    /** Whether "cardOpenEditor" can act with keyboard focus on `focused` (null: none): focus must be on the canvas,
     *  inside it or on a parent of it, and the card holding focus, else the one selected card, must offer an editor. */
    bool canOpenCardEditor(const juce::Component* focused) const;
    /** Opens that card's editor window, exactly as its editor button does. False when canOpenCardEditor() is. */
    bool openCardEditor(const juce::Component* focused);

    /** Whether "cardTogglePolarity" can act with focus on `focused`: a Macros control, or the Uni / Bi chip it carries.
     */
    bool canTogglePolarity(const juce::Component* focused, bool padYAxis = false) const;
    /** Flips that controller's polarity exactly as a click on its chip does. A pad's X axis for the pad itself, its Y
     *  axis with `padYAxis` ("cardTogglePolarityY"), which acts on a pad only. */
    bool togglePolarity(const juce::Component* focused, bool padYAxis = false);

private:
    synth::PolarityChip* polarityChipFor(const juce::Component* focused, bool padYAxis) const;
    std::optional<synth::ui::MacroController> focusedController(const juce::Component* focused) const;
    juce::Button* cardEditorButtonFor(const juce::Component* focused) const;
    juce::Button* foldedCardEditButtonFor(const juce::Component* focused) const;
    bool matches(const juce::KeyPress& key, const char* actionId, const juce::KeyPress& fallback) const;
    bool focusIsInsideACanvasChild() const;

    GraphEditor& editor_;
    AppUndoManager* undo_ = nullptr;
    const ShortcutManager* shortcuts_ = nullptr;
    std::unique_ptr<synth::ui::EqCompareSource> eqCompare_;
    std::unique_ptr<synth::ui::EQCardTicks> eqCardTicks_; // never null
    std::unique_ptr<synth::ui::EqClashScan> eqClashScan_;
    std::unique_ptr<synth::ui::AllEqsHost> allEqs_; // never null; after eqCompare_ and eqClashScan_, its window's
};
