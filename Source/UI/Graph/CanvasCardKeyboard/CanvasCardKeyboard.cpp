// CanvasCardKeyboard.cpp
//
// The canvas's card keys (docs/layout/selection.md#keyboard). The canvas selection IS the
// keyboard card focus: an arrow changes the selection the mouse would, so the theme's selected
// treatment (accent border and glow) is the card's ring and there is no second "focused card".

#include "CanvasCardKeyboard.h"

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CardBody/PolarityChip.h"
#include "UI/Graph/CardLayoutEditor/OnCard/ControllerPanel/MacroControllerPanel.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"
#include "UI/ModuleViews/EQCompare/EQCardTicks.h"
#include "UI/ModuleViews/EQCompare/EqCompareSource.h"
#include "UI/ModuleViews/EQScan/EqClashScan.h"

namespace {

using synth::ui::CardDirection;

struct DirectionKey {
    const char* selectAction;
    const char* moveAction;
    int keyCode;
    CardDirection direction;
    juce::Point<int> step;
};

// The four directions with their default keys: bare arrows select, Alt+arrows move.
const DirectionKey kDirections[] = {
    {"canvasSelectCardLeft", "canvasMoveCardLeft", juce::KeyPress::leftKey, CardDirection::Left, {-1, 0}},
    {"canvasSelectCardRight", "canvasMoveCardRight", juce::KeyPress::rightKey, CardDirection::Right, {1, 0}},
    {"canvasSelectCardUp", "canvasMoveCardUp", juce::KeyPress::upKey, CardDirection::Up, {0, -1}},
    {"canvasSelectCardDown", "canvasMoveCardDown", juce::KeyPress::downKey, CardDirection::Down, {0, 1}},
};

ModuleComponent* findCard(GraphEditor& editor, juce::AudioProcessorGraph::NodeID id) {
    for (auto* card : editor.getModuleComponents())
        if (card != nullptr && card->getNodeId() == id)
            return card;
    return nullptr;
}

} // namespace

CanvasCardKeyboard::CanvasCardKeyboard(GraphEditor& editor, AppUndoManager* undoManager)
    : editor_(editor)
    , undo_(undoManager)
    , eqCardTicks_(std::make_unique<synth::ui::EQCardTicks>())
    , allEqs_(std::make_unique<synth::ui::AllEqsHost>(editor, *this, undoManager)) {}

CanvasCardKeyboard::~CanvasCardKeyboard() = default;

void CanvasCardKeyboard::setEqCompareSource(std::unique_ptr<synth::ui::EqCompareSource> source) {
    eqCompare_ = std::move(source);
    for (auto* card : editor_.getModuleComponents()) // an EQ card that was built first gets its Compare button now
        if (card != nullptr)
            card->resized();
}

void CanvasCardKeyboard::setEqClashScan(std::unique_ptr<synth::ui::EqClashScan> scan) {
    allEqs_->close(); // it listens to the old one
    eqClashScan_ = std::move(scan);
}

void CanvasCardKeyboard::graphSettled() {
    std::vector<juce::String> alive;
    for (auto* node : editor_.getAudioEngine().getGraph().getNodes())
        alive.push_back(node->properties["uuid"].toString());
    eqCardTicks_->retainOnly(alive);
    allEqs_->graphSettled();
}

void CanvasCardKeyboard::closeForAnotherProject() {
    if (eqClashScan_ != nullptr)
        eqClashScan_->closeForAnotherProject();
    allEqs_->close();
    eqCardTicks_->clear();
}

// Strict once a manager is installed (a cleared binding means no key), the default key without
// one -- the same contract as PianoRollComponent::matchesAction.
bool CanvasCardKeyboard::matches(const juce::KeyPress& key, const char* actionId,
                                 const juce::KeyPress& fallback) const {
    if (shortcuts_ == nullptr)
        return key == fallback;
    const auto binding = shortcuts_->getBinding(actionId);
    return binding.isValid() && ShortcutManager::keyPressMatches(binding, key);
}

// A key that bubbled up from a control inside a card (a toggle ignoring Left, a combo) or from the
// Mod Matrix must not move the canvas selection out from under it. No focused component at all is
// a headless test driving the canvas directly.
bool CanvasCardKeyboard::focusIsInsideACanvasChild() const {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    return focused != nullptr && focused != &editor_ && editor_.isParentOf(focused);
}

bool CanvasCardKeyboard::keyPressed(const juce::KeyPress& key) {
    if (focusIsInsideACanvasChild())
        return false;

    for (const auto& d : kDirections) {
        if (matches(key, d.selectAction, juce::KeyPress(d.keyCode, juce::ModifierKeys::noModifiers, 0)))
            return selectInDirection(d.direction);
        if (matches(key, d.moveAction, juce::KeyPress(d.keyCode, juce::ModifierKeys::altModifier, 0)))
            return moveSelectionBy(d.step);
    }
    if (matches(key, "canvasEnterCard", juce::KeyPress(juce::KeyPress::returnKey)))
        return enterSelectedCard();
    if (matches(key, "cardOpenEditor", juce::KeyPress('e', juce::ModifierKeys::noModifiers, 0)))
        return openCardEditor(juce::Component::getCurrentlyFocusedComponent());
    return false;
}

// The key reaches a card control through the command, never through keyPressed above (a control in a card keeps the
// canvas's own keys away). The chip is found from the focused control, so a text field or a control with no chip is
// left alone and the key falls through to whatever it was.
synth::PolarityChip* CanvasCardKeyboard::polarityChipFor(const juce::Component* focused, bool padYAxis) const {
    if (focused == nullptr || dynamic_cast<const juce::TextEditor*>(focused) != nullptr || !editor_.isParentOf(focused))
        return nullptr;
    auto* chip = synth::PolarityChip::forFocus(const_cast<juce::Component*>(focused), padYAxis);
    return chip != nullptr && chip->isVisible() && chip->isEnabled() ? chip : nullptr;
}

bool CanvasCardKeyboard::canTogglePolarity(const juce::Component* focused, bool padYAxis) const {
    return polarityChipFor(focused, padYAxis) != nullptr;
}

bool CanvasCardKeyboard::togglePolarity(const juce::Component* focused, bool padYAxis) {
    auto* chip = polarityChipFor(focused, padYAxis);
    if (chip == nullptr)
        return false;
    chip->activate();
    return true;
}

// The key is also a command (so the command palette lists it), which reaches this from anywhere no one took the key:
// the focus test keeps it a canvas key, so E in a mixer column with no EQ never opens a card's window out of view.
juce::Button* CanvasCardKeyboard::cardEditorButtonFor(const juce::Component* focused) const {
    if (focused != nullptr && focused != &editor_ && !editor_.isParentOf(focused) && !focused->isParentOf(&editor_))
        return nullptr;
    if (dynamic_cast<const juce::TextEditor*>(focused) != nullptr)
        return nullptr;
    ModuleComponent* card = nullptr;
    for (auto* candidate : editor_.getModuleComponents())
        if (candidate != nullptr && focused != nullptr && (candidate == focused || candidate->isParentOf(focused)))
            card = candidate;
    if (card == nullptr)
        card = getSingleSelectedCard();
    if (card != nullptr && card->isVisible())
        return card->cardEditorButton();
    return foldedCardEditButtonFor(focused); // a folded macro hides its members, whose cards are not visible
}

// A folded custom card: its Edit button, from a key on the card (or one of its controls) or when it is the selection.
juce::Button* CanvasCardKeyboard::foldedCardEditButtonFor(const juce::Component* focused) const {
    MacroCardComponent* found = nullptr;
    for (const auto& macro : editor_.getMacros().getAll())
        if (auto* face = editor_.getMacroController().getMacroCard(macro.id);
            face != nullptr && face->isVisible() && focused != nullptr &&
            (face == focused || face->isParentOf(focused)))
            found = face;
    if (found == nullptr)
        found = editor_.getMacroController().getMacroCard(selectedMacroId());
    return found != nullptr && found->isVisible() ? found->getEditButton() : nullptr;
}

// A focused Macros controller wins over the card it is on: the key opens that controller's settings.
bool CanvasCardKeyboard::canOpenCardEditor(const juce::Component* focused) const {
    return focusedController(focused).has_value() || cardEditorButtonFor(focused) != nullptr;
}

std::optional<synth::ui::MacroController> CanvasCardKeyboard::focusedController(const juce::Component* focused) const {
    if (dynamic_cast<const juce::TextEditor*>(focused) != nullptr)
        return std::nullopt;
    return synth::ui::macroControllerAt(editor_, focused);
}

bool CanvasCardKeyboard::openCardEditor(const juce::Component* focused) {
    if (const auto controller = focusedController(focused); controller.has_value())
        return synth::ui::openMacroControllerPanel(editor_, *controller);
    auto* button = cardEditorButtonFor(focused);
    if (button == nullptr || !button->onClick)
        return false;
    button->onClick();
    return true;
}

// Only visible cards count, as for selectAdjacentModule: a collapsed macro hides its members. A
// multi-selection moves from its most recently added card. With no card in that direction the
// key is still consumed and nothing changes.
bool CanvasCardKeyboard::selectInDirection(CardDirection direction) {
    std::vector<synth::ui::StepModule> cards;
    for (auto* card : editor_.getModuleComponents())
        if (card != nullptr && card->getModule() != nullptr && card->isVisible())
            cards.push_back({card->getNodeId(), card->getBounds().toFloat()});
    // A folded macro's card is a card too: it takes a stand-in id no graph node has.
    constexpr juce::uint32 kMacroIdBase = 0xF0000000u;
    std::vector<MacroCardComponent*> folded;
    for (const auto& macro : editor_.getMacros().getAll())
        if (auto* card = editor_.getMacroController().getMacroCard(macro.id); card != nullptr && card->isVisible()) {
            cards.push_back({juce::AudioProcessorGraph::NodeID{kMacroIdBase + (juce::uint32)folded.size()},
                             card->getBounds().toFloat()});
            folded.push_back(card);
        }
    if (cards.empty())
        return false;

    const auto selected = editor_.getSelectedNodes();
    auto from = selected.empty() ? juce::AudioProcessorGraph::NodeID{} : selected.back();
    for (size_t i = 0; i < folded.size(); ++i)
        if (folded[i]->getMacroId() == selectedMacroId())
            from = juce::AudioProcessorGraph::NodeID{kMacroIdBase + (juce::uint32)i};
    const auto target = synth::ui::nearestCardInDirection(cards, from, direction);
    if (target.uid == 0)
        return true;

    // Keyboard focus stays on the canvas while the selection moves, so nothing a screen reader
    // follows changes: say which card the arrow landed on.
    juce::String landed;
    if (target.uid >= kMacroIdBase) {
        const auto& macroId = folded[target.uid - kMacroIdBase]->getMacroId();
        editor_.getMacroController().selectMacro(macroId, /*additive=*/false);
        if (const auto* macro = editor_.getMacros().find(macroId))
            landed = macro->name;
    } else {
        editor_.selectModule(target, /*additive=*/false);
        if (auto* card = findCard(editor_, target))
            landed = card->getTitle();
    }
    if (landed.isNotEmpty())
        juce::AccessibilityHandler::postAnnouncement(landed + ", card",
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
    for (const auto& c : cards)
        if (c.id == target && !editor_.getVisibleCanvasRect().contains(c.bounds))
            editor_.flyViewTo(c.bounds.getCentre());
    return true;
}

// Mirrors ModuleComponent::mouseUp's commit exactly: one card snaps and de-overlaps through
// finalizeModuleDrag inside a captureBeforeState/pushSnapshotFromCapture pair; a group moves as one
// rigid body through beginSelectionDrag/dragSelectionBy/finalizeSelectionDrag, recorded with the
// macros so a carried nested macro moves in the same step. A destination that overlaps a
// neighbour is pushed to the nearest free slot, as a drop there would be. A selection holding a
// collapsed macro's hidden members is left alone: only the macro card's own drag moves its bounds.
bool CanvasCardKeyboard::moveSelectionBy(juce::Point<int> gridSteps) {
    const auto selected = editor_.getSelectedNodes();
    if (selected.empty())
        return false;
    for (auto id : selected)
        if (auto* c = findCard(editor_, id); c != nullptr && !c->isVisible())
            return false;

    auto& graph = editor_.getAudioEngine().getGraph();
    const auto delta = gridSteps * synth::LayoutUtil::kGridSize;

    if (undo_ != nullptr)
        undo_->captureBeforeState(graph);
    editor_.beginSelectionDrag();
    if (editor_.isSelectionDragActive()) {
        editor_.dragSelectionBy(delta, nullptr);
        auto doFinalize = [this] { editor_.finalizeSelectionDrag(); };
        if (undo_ != nullptr)
            undo_->recordGraphAndMacroChange(graph, editor_.getMacros(), doFinalize,
                                             undo_->takeCapturedGraphBeforeState());
        else
            doFinalize();
        return true;
    }
    editor_.cancelSelectionDrag();

    ModuleComponent* card = nullptr;
    for (auto id : selected)
        if (auto* c = findCard(editor_, id); c != nullptr && (card == nullptr || !editor_.isOutputDockNode(id)))
            card = c;
    if (card != nullptr) {
        card->setTopLeftPosition(card->getPosition() + delta);
        editor_.finalizeModuleDrag(card);
    }
    if (undo_ != nullptr)
        undo_->pushSnapshotFromCapture(graph);
    return card != nullptr;
}

bool CanvasCardKeyboard::enterSelectedCard() {
    const auto selected = editor_.getSelectedNodes();
    if (selected.empty())
        return false;
    auto* card = findCard(editor_, selected.back());
    if (card != nullptr && card->isVisible())
        return card->enterFromKeyboard();
    // The selection is a folded macro's hidden members: Return steps into its face.
    auto* face = editor_.getMacroController().getMacroCard(selectedMacroId());
    return face != nullptr && face->isVisible() && face->enterFaceFromKeyboard();
}

ModuleComponent* CanvasCardKeyboard::getSingleSelectedCard() const {
    const auto selected = editor_.getSelectedNodes();
    return selected.size() == 1 ? findCard(editor_, selected.front()) : nullptr;
}

bool CanvasCardKeyboard::canRenameSelectedModule() const {
    auto* card = getSingleSelectedCard();
    if (card != nullptr && card->isVisible() && card->canRename())
        return true;
    return selectedMacroId().isNotEmpty();
}

juce::String CanvasCardKeyboard::selectedMacroId() const {
    // The outermost macro whose whole (nested) member set is the selection: an inner macro that is
    // the only child of its parent selects the same nodes, and the parent is the one the user sees.
    juce::String found;
    for (const auto& macro : editor_.getMacros().getAll())
        if (editor_.getMacroController().isMacroSelected(macro.id) && (found.isEmpty() || macro.parentId.isEmpty()))
            found = macro.id;
    return found;
}

bool CanvasCardKeyboard::canReplaceSelectedModule() const {
    auto* card = getSingleSelectedCard();
    return card != nullptr && card->isVisible() && card->canReplace();
}

bool CanvasCardKeyboard::canRename(const juce::String& rowNode) const {
    return rowNode.isNotEmpty() || canRenameSelectedModule();
}

bool CanvasCardKeyboard::renameNode(const juce::String& uuid) {
    // A voice is named after its group when it has a name, so that is what Rename edits.
    if (const auto* macro = editor_.getMacros().findByMember(uuid); macro != nullptr && macro->name.isNotEmpty()) {
        editor_.promptRenameMacro(macro->id);
        return true;
    }
    for (auto* node : editor_.getAudioEngine().getGraph().getNodes())
        if (node->properties["uuid"].toString() == uuid)
            for (auto* card : editor_.getModuleComponents())
                if (card != nullptr && card->getNodeId() == node->nodeID && card->canRename()) {
                    card->beginTitleRename();
                    return true;
                }
    return false;
}

bool CanvasCardKeyboard::renameSelectedModule() {
    auto* card = getSingleSelectedCard();
    if (card != nullptr && card->isVisible() && card->canRename()) {
        card->beginTitleRename();
        return true;
    }
    const auto macroId = selectedMacroId();
    if (macroId.isEmpty())
        return false;
    // A folded macro renames inline on its own card; an open one has no card, so it asks in a dialog.
    const auto* macro = editor_.getMacros().find(macroId);
    if (macro != nullptr && macro->collapsed)
        if (auto* macroCard = editor_.getMacroController().getMacroCard(macroId);
            macroCard != nullptr && macroCard->isVisible()) {
            macroCard->beginRename();
            return true;
        }
    editor_.promptRenameMacro(macroId);
    return true;
}

bool CanvasCardKeyboard::replaceSelectedModule() {
    if (!canReplaceSelectedModule())
        return false;
    getSingleSelectedCard()->beginReplace();
    return true;
}
