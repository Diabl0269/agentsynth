// Concern: MixerInsertList's mouse, menus and edits: the effect picker and add flow, and move/remove, each ONE
// recordGraphAndMacroChange around MixerModel's Core splice primitives (docs/mixer/mixer.md#adding-an-insert).
#include "MixerInsertList.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Layout/PopupHost.h"

#include "AppUndoManager.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerSends/MixerBusHead.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/CableColour.h"
#include "UI/Graph/CardRemovalAnimation.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/InsertGap/InsertGapKeyboard.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Graph/ModuleComponent/ReplaceWithPicker.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Mixer/MixerIconColumns.h"
#include "UI/Mixer/MixerRowWash.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"
#include <utility>

namespace synth::ui {
namespace {

using Kind = synth::MixerInsertEntry::Kind;

bool isSet(juce::AudioProcessorGraph::NodeID id) { return id != juce::AudioProcessorGraph::NodeID{}; }

// The library categories the effect picker lists: the stereo-in, stereo-out effects that sit in a chain.
const juce::StringArray kEffectHeaders{"Filters", "Modulation FX", "Time FX", "Dynamics"};
constexpr int kMaxRecent = 3;

const juce::StringArray& addableModuleTypes() {
    static const juce::StringArray types = [] {
        juce::StringArray out;
        for (const auto& category : moduleChoiceCategories())
            if (kEffectHeaders.contains(category.header))
                for (const auto& module : category.modules)
                    out.add(module.name);
        return out;
    }();
    return types;
}

// This session's last picks, newest first: the picker's "Recent" group.
juce::StringArray& recentPicks() {
    static juce::StringArray recent;
    return recent;
}

void rememberPick(const juce::String& type) {
    auto& recent = recentPicks();
    recent.removeString(type);
    recent.insert(0, type);
    while (recent.size() > kMaxRecent)
        recent.remove(recent.size() - 1);
}

juce::String nodeUuid(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID id) {
    auto* node = graph.getNodeForId(id);
    auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    return module != nullptr ? juce::String(module->getNodeUuid()) : juce::String();
}

juce::AudioProcessorGraph::NodeID nodeWithUuid(juce::AudioProcessorGraph& graph, const juce::String& uuid) {
    for (auto* node : graph.getNodes())
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
            if (uuid.isNotEmpty() && juce::String(module->getNodeUuid()) == uuid)
                return node->nodeID;
    return {};
}

// True when `from` cables straight into `to` on a signal edge -- the one place an add can splice in.
bool cablesInto(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID from,
                juce::AudioProcessorGraph::NodeID to) {
    const auto connections = graph.getConnections();
    return std::any_of(connections.begin(), connections.end(), [&](const auto& c) {
        return c.source.nodeID == from && c.destination.nodeID == to && isSignalEdge(graph, connections, c);
    });
}

} // namespace

const juce::StringArray& MixerInsertList::getAddableModuleTypes() noexcept { return addableModuleTypes(); }

void MixerInsertList::resetRecentPicksForTest() { recentPicks().clear(); }

std::function<void(std::unique_ptr<ModMatrixPicker>)>& MixerInsertList::pickerHookForTest() {
    static std::function<void(std::unique_ptr<ModMatrixPicker>)> hook;
    return hook;
}

std::function<void(juce::PopupMenu&, std::function<void(int)>)>& MixerInsertList::menuHookForTest() {
    static std::function<void(juce::PopupMenu&, std::function<void(int)>)> hook;
    return hook;
}

// ---- Mouse and menus -------------------------------------------------------------------------------------------

void MixerInsertList::presentRowMenu(juce::PopupMenu& menu, const std::optional<juce::Rectangle<int>>& keyboardAnchor,
                                     std::function<void(int)> chosen) {
    if (auto& hook = menuHookForTest()) {
        hook(menu, std::move(chosen));
        return;
    }
    menu.showMenuAsync(synth::ui::contextMenuOptions(keyboardAnchor), std::move(chosen));
}

bool MixerInsertList::showMenuForKeyboardRow(int rowIndex) {
    if (!isEditable() || rowIndex < 0 || rowIndex >= getRowCount())
        return false;
    if (isAddRow(rowIndex)) {
        activateAddRow();
        return true;
    }
    if (isDryRow(rowIndex)) {
        activateDryRow(rowIndex);
        return true;
    }
    const auto anchor = std::optional<juce::Rectangle<int>>(localAreaToGlobal(getRowBounds(rowIndex)));
    if (isSplitRow(rowIndex))
        showSplitMenu(rowIndex, anchor);
    else if (entryForRow(rowIndex) != nullptr)
        showRowMenu(rowIndex, anchor);
    else
        return false;
    return true;
}

// Mirrors mouseDown: what it acts on is the list's; a press it ignores (empty space under the rows, a list that
// cannot be edited) is a press on the strip, which selects it.
bool MixerInsertList::handlesPressAt(juce::Point<int> local) const {
    if (!isEditable())
        return false;
    return gapTargetAt(local).has_value() || rowIndexAt(local) >= 0 || danglingIndexAt(local) >= 0;
}

void MixerInsertList::mouseDown(const juce::MouseEvent& event) {
    pressedRow_ = -1;
    rowDrag_.discard();
    if (onRowPressed) // a left press on a row starts over with that row; its menu acts on the selection it is in
        onRowPressed(gapTargetAt(event.getPosition()) ? -1 : rowIndexAt(event.getPosition()), event.mods.isPopupMenu());
    if (!isEditable())
        return;
    if (const auto gap = gapTargetAt(event.getPosition()); gap && !event.mods.isPopupMenu()) {
        showAddPicker(*gap, juce::Rectangle<int>(event.x, event.y, 1, 1));
        return;
    }
    const int row = rowIndexAt(event.getPosition());
    if (row < 0 && danglingIndexAt(event.getPosition()) >= 0)
        return; // a not-connected row has no menu and no drag; a double-click shows it on the canvas
    if (isAddRow(row)) {
        activateAddRow();
        return;
    }
    if (event.mods.isPopupMenu()) {
        if (isSplitRow(row))
            showSplitMenu(row);
        else if (isDryRow(row))
            activateDryRow(row);
        else if (row >= 0)
            showRowMenu(row);
        else if (canAddAtEnd())
            showAddPicker(endTarget(), juce::Rectangle<int>(event.x, event.y, 1, 1));
        return;
    }
    if (isSplitRow(row))
        setSplitOpen(row, !isSplitOpen(row));
    else if (isDryRow(row))
        activateDryRow(row);
    else if (isNameArea(event.getPosition())) {
        // A press on a name could be a plain click or the start of a reorder drag: mouseDrag and mouseUp tell them
        // apart by the animator's threshold, as the send list does.
        pressedRow_ = row;
        beginRowDrag(row, event);
    }
}

bool MixerInsertList::isDryRow(int rowIndex) const noexcept {
    const auto* entry = entryForRow(rowIndex);
    return entry != nullptr && entry->kind == Kind::DryPath;
}

// A dry path has no module to act on; its one action is the same "Add to path N" the split's menu offers.
void MixerInsertList::activateDryRow(int rowIndex) {
    const auto* entry = entryForRow(rowIndex);
    const int split = getParentSplitRow(rowIndex);
    if (entry == nullptr || entry->kind != Kind::DryPath || split < 0 || !isEditable())
        return;
    if (const auto target = pathAddTarget(split, entry->path))
        showAddPicker(*target, getRowBounds(rowIndex));
}

// A double-click on a module's name does what its "Show on canvas" button does. The first click of the pair armed a
// reorder press that ended as a plain click, so nothing else has happened.
void MixerInsertList::mouseDoubleClick(const juce::MouseEvent& event) {
    if (event.mods.isPopupMenu() || !onFocusModule)
        return;
    if (const int d = danglingIndexAt(event.getPosition()); d >= 0) {
        onFocusModule(dangling_[(size_t)d].uuid);
        return;
    }
    const auto* entry = entryForRow(rowIndexAt(event.getPosition()));
    if (entry != nullptr && entry->kind == Kind::Module && event.x < getWidth() - rowButtonsWidth(*entry))
        onFocusModule(entry->uuid);
}

void MixerInsertList::mouseMove(const juce::MouseEvent& event) {
    pointer_ = event.getPosition();
    updateHoverCursor(event.getPosition());
    int gap = -1;
    if (gapTargetAt(event.getPosition())) {
        // The boundary nearest the pointer: the top of the row it is closer to.
        const int row = rowIndexAt(event.getPosition().translated(0, kRowHeight / 2));
        gap = row >= 0 ? row : (int)visible_.size();
    }
    if (gap != hoverGap_) {
        hoverGap_ = gap;
        repaint();
    }
}

void MixerInsertList::mouseExit(const juce::MouseEvent&) {
    pointer_ = {-1, -1};
    if (!rowDrag_.animator().isDragging())
        endDragCursor(*this);
    if (hoverGap_ >= 0) {
        hoverGap_ = -1;
        repaint();
    }
}

void MixerInsertList::showSplitMenu(int rowIndex, const std::optional<juce::Rectangle<int>>& keyboardAnchor) {
    juce::PopupMenu menu;
    menu.addItem(1, isSplitOpen(rowIndex) ? "Fold paths" : "Show paths");
    menu.addItem(2, isSplitBypassed(visible_[(size_t)rowIndex]) ? "Turn every path back on" : "Bypass every path");
    menu.addSeparator();
    const int entryIndex = visible_[(size_t)rowIndex];
    menu.addItem(3, "Add before all paths", beforeSplitTarget(entryIndex, forkOfSplit(entryIndex)).has_value());
    menu.addItem(4, "Add after all paths", afterSplitTarget(entryIndex).has_value());
    const int paths = entryForRow(rowIndex)->pathCount;
    for (int p = 0; p < paths; ++p)
        menu.addItem(10 + p, "Add to path " + juce::String(p + 1), pathAddTarget(rowIndex, p).has_value());
    const auto area = getRowBounds(rowIndex);
    presentRowMenu(menu, keyboardAnchor, [this, rowIndex, entryIndex, paths, area](int result) {
        if (result == 1)
            setSplitOpen(rowIndex, !isSplitOpen(rowIndex));
        else if (result == 2)
            toggleBypassForRow(rowIndex);
        else if (result == 3 || result == 4) {
            const auto target =
                result == 3 ? beforeSplitTarget(entryIndex, forkOfSplit(entryIndex)) : afterSplitTarget(entryIndex);
            if (target)
                showAddPicker(*target, area);
        } else if (result >= 10 && result < 10 + paths)
            if (const auto target = pathAddTarget(rowIndex, result - 10))
                showAddPicker(*target, area);
    });
}

void MixerInsertList::showRowMenu(int rowIndex, const std::optional<juce::Rectangle<int>>& keyboardAnchor) {
    juce::PopupMenu menu;
    menu.addItem(1, "Move Up", canMoveRow(rowIndex, -1));
    menu.addItem(2, "Move Down", canMoveRow(rowIndex, 1));
    menu.addItem(3, "Remove");
    menu.addSeparator();
    // "Add after": right behind this module, before whatever it feeds (a fork module feeds several, so none).
    const auto node = entryForRow(rowIndex)->nodeId;
    const bool canAddAfter = graph_ != nullptr && isSet(synth::soleSignalNeighbour(*graph_, node, false, stripNodeId_));
    menu.addItem(4, "Add after", canAddAfter);
    const auto area = getRowBounds(rowIndex);
    presentRowMenu(menu, keyboardAnchor, [this, rowIndex, node, area](int result) {
        if (result == 1)
            moveRow(rowIndex, -1);
        else if (result == 2)
            moveRow(rowIndex, 1);
        else if (result == 3)
            removeRow(rowIndex);
        else if (result == 4)
            showAddPicker({node, {}}, area);
    });
}

// ---- Mutations -------------------------------------------------------------------------------------------------

// `holdPanelRebuild` brackets the undo step with holdRebuild(+1/-1): a move's step would wake the panel's catch-up
// rebuild, which frees this list while a drag is still committing; onMutated() does the one rebuild afterwards.
bool MixerInsertList::mutateAndNotify(const std::function<bool()>& mutation, bool holdPanelRebuild) {
    if (graph_ == nullptr || undoManager_ == nullptr || macros_ == nullptr || graphEditor_ == nullptr)
        return false;
    bool changed = false;
    // The edit can rebuild the mixer and destroy this list before it returns: the editor is copied and the liveness
    // pointer taken first (taking it afterwards would read the freed list), and the notification only runs while the
    // list is still alive.
    auto* graphEditor = graphEditor_;
    juce::Component::SafePointer<MixerInsertList> alive(this);
    auto hold = holdPanelRebuild ? holdRebuild : std::function<void(int)>();
    if (hold)
        hold(1);
    undoManager_->recordGraphAndMacroChange(*graph_, *macros_, [&] {
        changed = mutation();
        graphEditor->updateComponents();
    });
    if (hold)
        hold(-1);
    if (changed && alive != nullptr && onMutated)
        onMutated();
    return changed;
}

// Whether `row` and `other` are modules of one run: neighbours on screen and in the chain, at the same depth and on
// the same path with no split row between them.
bool MixerInsertList::inSameRun(int row, int other) const {
    const auto* a = entryForRow(row);
    const auto* b = entryForRow(other);
    if (a == nullptr || b == nullptr || a->kind != Kind::Module || b->kind != Kind::Module)
        return false;
    if (a->depth != b->depth || a->path != b->path)
        return false;
    const int lo = juce::jmin(row, other), hi = juce::jmax(row, other);
    for (int r = lo; r < hi; ++r)
        if (visible_[(size_t)r + 1] != visible_[(size_t)r] + 1)
            return false;
    for (int r = lo; r <= hi; ++r) {
        const auto& e = entries_[(size_t)visible_[(size_t)r]];
        if (e.kind != Kind::Module || e.depth != a->depth || e.path != a->path)
            return false;
    }
    return true;
}

// Whether the front row of the chain is one of `from` / `to` and generates the signal rather than processing it (an
// instrument, fed only note data): it stays first and nothing moves above it.
bool MixerInsertList::headIsSoundSource(int from, int to) const {
    if (juce::jmin(from, to) != 0)
        return false;
    const auto* head = entryForRow(0);
    const auto* node = head != nullptr && head->kind == Kind::Module ? graph_->getNodeForId(head->nodeId) : nullptr;
    const auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    if (module == nullptr)
        return false;
    return synth::ui::categoryFor(module->getModuleType()) == synth::ui::ModuleCategory::Sources;
}

// Whether moving the module at `from` to `to`'s place is a move the graph will take: on a straight chain any place
// but the front of a bus's own chain (nothing feeds it, so there is nothing to splice against there) and any place
// that moves a sound source at the head of the chain, or moves a row above it (nothing feeds it, so it stays first);
// on a split chain's run only where the module it lands beside has one signal neighbour on that side. The list shows
// only the moves this allows, so a drag's preview is always what the drop commits.
bool MixerInsertList::moveFeasible(int from, int to) const {
    if (from == to || !isEditable() || animatingSplit_ >= 0 || !inSameRun(from, to))
        return false;
    if (graph_ != nullptr && headIsSoundSource(from, to))
        return false;
    if (!hasSplits_)
        return isSet(sourceNodeId_) || (from != 0 && to != 0);
    if (graph_ == nullptr)
        return false;
    const auto node = entryForRow(from)->nodeId;
    const auto neighbour =
        synth::soleSignalNeighbour(*graph_, entryForRow(to)->nodeId, /*upstream*/ to < from, stripNodeId_);
    return isSet(neighbour) && neighbour != node;
}

// The rows a drag of `rowIndex` can land on: the run's rows reachable one feasible step at a time either way.
std::pair<int, int> MixerInsertList::moveRunOf(int rowIndex) const {
    int first = rowIndex, last = rowIndex;
    while (moveFeasible(rowIndex, first - 1))
        --first;
    while (moveFeasible(rowIndex, last + 1))
        ++last;
    return first == last ? std::pair<int, int>{-1, -1} : std::pair<int, int>{first, last};
}

bool MixerInsertList::moveRowTo(int fromRow, int toRow) {
    if (!moveFeasible(fromRow, toRow))
        return false;
    const auto nodeId = entryForRow(fromRow)->nodeId;
    // The cards follow the new order inside the same undo record, so one undo restores the chain and the canvas.
    const auto [runBefore, runAfter] = runOrderAround(fromRow, toRow);
    const auto andFollow = [this, before = runBefore, after = runAfter](bool moved) {
        if (moved)
            if (graphEditor_ != nullptr)
                synth::followReorderOnCanvas(*graphEditor_, before, after);
        return moved;
    };
    if (hasSplits_) {
        const auto targetId = entryForRow(toRow)->nodeId;
        return mutateAndNotify(
            [&] {
                return andFollow(toRow < fromRow ? synth::moveInsertBefore(*graph_, nodeId, targetId, stripNodeId_)
                                                 : synth::moveInsertAfter(*graph_, nodeId, targetId, stripNodeId_));
            },
            true);
    }

    // The new neighbours: remove the row from the list, then read off whichever entries land either side of `toRow`
    // in what remains -- the track source / the strip itself stand in for a missing neighbour at either end.
    std::vector<synth::MixerInsertEntry> without = entries_;
    without.erase(without.begin() + fromRow);
    const int insertAt = juce::jlimit(0, (int)without.size(), toRow);
    const auto predecessorId = insertAt == 0 ? sourceNodeId_ : without[(size_t)insertAt - 1].nodeId;
    const auto successorId = insertAt >= (int)without.size() ? stripNodeId_ : without[(size_t)insertAt].nodeId;
    return mutateAndNotify(
        [&] { return andFollow(synth::reorderInsert(*graph_, nodeId, predecessorId, successorId, stripNodeId_)); },
        true);
}

// spliceOutInsert bridges every predecessor to every successor, so a split's fork or merge module, or a module on a
// path, comes out as cleanly as one on a straight chain. A split row is not a node and cannot be removed; in a
// selection it is passed over.
void MixerInsertList::removeRow(int rowIndex) {
    const auto* row = entryForRow(rowIndex);
    if (row == nullptr || row->kind != Kind::Module || !isEditable())
        return;
    std::vector<juce::AudioProcessorGraph::NodeID> nodes;
    std::vector<juce::String> uuids;
    const auto [first, last] = wash_->rowsActedOn(rowIndex);
    for (int r = first; r <= last; ++r)
        if (const auto* entry = entryForRow(r); entry != nullptr && entry->kind == Kind::Module) {
            nodes.push_back(entry->nodeId);
            uuids.push_back(entry->uuid);
        }
    const auto removeOne = [&](juce::AudioProcessorGraph::NodeID nodeId, const juce::String& uuid) {
        if (!synth::spliceOutInsert(*graph_, nodeId, stripNodeId_))
            return false;
        // Unbind any UI object holding a raw pointer into `nodeId` (the column's
        // own MixerEqThumbnail, if this is its bound EQ) BEFORE removeNode() frees the processor
        // it points at -- see onBeforeNodeRemoved's own comment.
        if (onBeforeNodeRemoved)
            onBeforeNodeRemoved(nodeId);
        graphEditor_->getCardKeyboard().getAllEqs().beforeNodesRemoved({nodeId});
        graphEditor_->getMacroController().dropFacesBoundTo(
            {nodeId}); // a folded macro's face may hold this node's parameters
        graph_->removeNode(nodeId);
        macros_->removeMemberEverywhere(uuid);
        return true;
    };
    removeWithCardExit(*graphEditor_, nodes, [&] {
        mutateAndNotify([&] {
            bool removed = false;
            for (size_t i = 0; i < nodes.size(); ++i)
                removed = removeOne(nodes[i], uuids[i]) || removed;
            return removed;
        });
    });
}

// An add lands at the end of the chain, between its last top-level row and the strip. A chain whose last top-level
// row is a split meets the strip on several cables: the add then goes across all of them, so the merged paths run
// through it.
bool MixerInsertList::canAddAtEnd() const noexcept {
    if (!isEditable() || stripNodeId_ == juce::AudioProcessorGraph::NodeID{})
        return false;
    for (auto it = entries_.rbegin(); it != entries_.rend(); ++it)
        if (it->depth == 0)
            return it->kind == Kind::Module || (it->kind == Kind::Split && endAcrossTarget_.has_value());
    return isSet(sourceNodeId_) || isEmptyBusChain();
}

// A bus has no source to add after, so an emptied chain adds straight in front of the strip.
bool MixerInsertList::isEmptyBusChain() const noexcept {
    return !isSet(sourceNodeId_) && graph_ != nullptr && synth::isBusStrip(*graph_, stripNodeId_);
}

MixerInsertList::AddTarget MixerInsertList::endTarget() const {
    for (auto it = entries_.rbegin(); it != entries_.rend(); ++it)
        if (it->depth == 0) {
            if (it->kind == Kind::Split && endAcrossTarget_.has_value())
                return *endAcrossTarget_;
            return {it->nodeId, stripNodeId_};
        }
    if (isEmptyBusChain()) {
        AddTarget target(stripNodeId_, stripNodeId_);
        target.busHead = true;
        return target;
    }
    return {sourceNodeId_, stripNodeId_};
}

// The node whose cables feed the split's paths: the module on the row above it, or the track source at the top.
juce::AudioProcessorGraph::NodeID MixerInsertList::forkOfSplit(int splitEntry) const {
    if (graph_ == nullptr || splitEntry < 0 || splitEntry >= (int)entries_.size())
        return {};
    return nodeWithUuid(*graph_, entries_[(size_t)splitEntry].uuid);
}

// Every node of the split's paths, plus its fork (a dry path is the fork's own cable to the merge).
std::vector<juce::AudioProcessorGraph::NodeID> MixerInsertList::splitRegion(int splitEntry) const {
    std::vector<juce::AudioProcessorGraph::NodeID> region;
    const auto push = [&region](juce::AudioProcessorGraph::NodeID id) {
        if (isSet(id) && std::find(region.begin(), region.end(), id) == region.end())
            region.push_back(id);
    };
    push(forkOfSplit(splitEntry));
    for (int i = splitEntry + 1; i < subtreeEnd(splitEntry); ++i) {
        const auto& entry = entries_[(size_t)i];
        push(entry.kind == Kind::Module ? entry.nodeId : nodeWithUuid(*graph_, entry.uuid));
    }
    return region;
}

std::optional<MixerInsertList::AddTarget>
MixerInsertList::beforeSplitTarget(int splitEntry, juce::AudioProcessorGraph::NodeID fork) const {
    if (graph_ == nullptr || !isSet(fork) || splitEntry < 0 || entries_[(size_t)splitEntry].kind != Kind::Split)
        return std::nullopt;
    const auto exits = synth::liveExitsOf(*graph_, {fork}, stripNodeId_);
    if (exits.empty())
        return std::nullopt;
    AddTarget target(fork, exits.front());
    target.acrossPredecessors = {fork};
    target.acrossSuccessors = exits;
    return target;
}

std::optional<MixerInsertList::AddTarget> MixerInsertList::afterSplitTarget(int splitEntry) const {
    if (graph_ == nullptr || splitEntry < 0 || splitEntry >= (int)entries_.size() ||
        entries_[(size_t)splitEntry].kind != Kind::Split)
        return std::nullopt;
    const auto region = splitRegion(splitEntry);
    const auto exits = synth::liveExitsOf(*graph_, region, stripNodeId_);
    if (region.empty() || exits.size() != 1) // a split's paths meet at one node
        return std::nullopt;
    // The card anchors on a path's last module, the fork only when every path is dry.
    for (size_t i = 0; i < region.size(); ++i) {
        const auto node = region[(i + 1) % region.size()];
        if (cablesInto(*graph_, node, exits.front())) {
            AddTarget target(node, exits.front());
            target.behindPaths = true;
            target.acrossPredecessors = region;
            target.acrossSuccessors = exits;
            return target;
        }
    }
    return std::nullopt;
}

void MixerInsertList::addModule(const juce::String& moduleTypeName) {
    if (canAddAtEnd())
        addModuleAt(moduleTypeName, endTarget());
}

void MixerInsertList::activateAddRow() {
    if (hasAddRow())
        showAddPicker(endTarget(), getRowBounds(getAddRowIndex()));
}

// The line between two rows offers an add when the two share a cable: two neighbouring modules on the same path, or
// (at the very top) the track source and a first top-level module. A split row is not a node: the line above it adds in
// front of all its paths (after the module or source that feeds them) and the line below its last path adds behind all
// of them (before the module they merge into).
std::optional<MixerInsertList::AddTarget> MixerInsertList::gapTargetAt(juce::Point<int> position) const {
    constexpr int kReach = 3;
    if (!isEditable() || position.x >= getWidth() - mixer_columns::kToggleColumnWidth || visible_.empty())
        return std::nullopt;
    for (int boundary = 0; boundary < (int)visible_.size(); ++boundary) {
        if (std::abs(position.y - rowTop(boundary)) > kReach)
            continue;
        const int belowIndex = visible_[(size_t)boundary];
        const auto& below = entries_[(size_t)belowIndex];
        if (boundary == 0) {
            if (below.depth != 0 || !isSet(sourceNodeId_))
                return std::nullopt;
            if (below.kind == Kind::Split)
                return beforeSplitTarget(belowIndex, sourceNodeId_);
            return below.kind == Kind::Module ? std::optional<AddTarget>(AddTarget{sourceNodeId_, below.nodeId})
                                              : std::nullopt;
        }
        const auto& above = entries_[(size_t)visible_[(size_t)boundary - 1]];
        const bool adjacent = belowIndex == visible_[(size_t)boundary - 1] + 1;
        const bool sameRun =
            adjacent && above.kind == Kind::Module && above.depth == below.depth && above.path == below.path;
        if (below.kind == Kind::Split)
            return sameRun ? beforeSplitTarget(belowIndex, above.nodeId) : std::nullopt;
        if (below.kind != Kind::Module)
            return std::nullopt;
        if (sameRun)
            return AddTarget{above.nodeId, below.nodeId};
        return afterSplitEndingAt(belowIndex);
    }
    return std::nullopt;
}

// The add behind the split whose paths end right where entry `entryIndex` begins, when that entry is the module they
// merge into (same depth and path as the split).
std::optional<MixerInsertList::AddTarget> MixerInsertList::afterSplitEndingAt(int entryIndex) const {
    const auto& below = entries_[(size_t)entryIndex];
    for (int i = entryIndex - 1; i >= 0 && entries_[(size_t)i].depth >= below.depth; --i) {
        const auto& candidate = entries_[(size_t)i];
        if (candidate.kind == Kind::Split && candidate.depth == below.depth && candidate.path == below.path &&
            subtreeEnd(i) == entryIndex)
            return afterSplitTarget(i);
    }
    return std::nullopt;
}

// The end of path `path`: after its last module, across the split the path ends in, or (a dry path) on the fork's
// own cable to the merge.
std::optional<MixerInsertList::AddTarget> MixerInsertList::pathAddTarget(int rowIndex, int path) const {
    const auto* split = entryForRow(rowIndex);
    if (split == nullptr || split->kind != Kind::Split || graph_ == nullptr)
        return std::nullopt;
    const int entryIndex = visible_[(size_t)rowIndex];
    const int end = subtreeEnd(entryIndex);
    int current = -1;
    int last = -1;
    for (int i = entryIndex + 1; i < end; ++i) {
        const auto& entry = entries_[(size_t)i];
        if (entry.depth != split->depth + 1)
            continue;
        current = entry.path;
        if (current == path && (entry.kind == Kind::Module || entry.kind == Kind::Split))
            last = i;
    }
    if (last >= 0 && entries_[(size_t)last].kind == Kind::Split)
        return afterSplitTarget(last); // the path ends in a nested split: the add goes behind its paths
    if (last >= 0)
        return AddTarget{entries_[(size_t)last].nodeId, {}};
    // A dry path: the fork cables straight into the merge.
    const auto fork = forkOfSplit(entryIndex);
    const auto exits = synth::liveExitsOf(*graph_, splitRegion(entryIndex), stripNodeId_);
    if (!isSet(fork) || exits.size() != 1 || !cablesInto(*graph_, fork, exits.front()))
        return std::nullopt;
    return AddTarget{fork, exits.front()};
}

std::vector<juce::String> MixerInsertList::effectPickerTypesForTest() {
    std::vector<juce::String> types;
    for (const auto& type : recentPicks())
        types.push_back(type);
    for (const auto& type : addableModuleTypes())
        types.push_back(type);
    return types;
}

// The shared searchable list (ModMatrixPicker), as "Replace with..." uses it: "Recent" first, then the effect
// categories under the library's own headers. A pick may land after a rebuild destroyed this list, so it goes
// through a SafePointer.
void MixerInsertList::showAddPicker(AddTarget target, juce::Rectangle<int> area) {
    if (!isEditable())
        return;
    std::vector<ModMatrixPicker::Item> items;
    std::vector<juce::String> types;
    auto add = [&](const juce::String& category, const juce::String& type) {
        types.push_back(type);
        ModMatrixPicker::Item item;
        item.id = (int)types.size();
        item.category = category;
        item.text = type;
        items.push_back(std::move(item));
    };
    for (const auto& type : recentPicks())
        add("Recent", type);
    for (const auto& category : moduleChoiceCategories())
        if (kEffectHeaders.contains(category.header))
            for (const auto& module : category.modules)
                add(category.header, module.name);

    juce::Component::SafePointer<MixerInsertList> safe(this);
    auto picker = std::make_unique<ModMatrixPicker>("effect", std::move(items), 0, [safe, types, target](int id) {
        if (safe != nullptr && id >= 1 && id <= (int)types.size())
            safe->addModuleAndFocus(types[(size_t)id - 1], target);
    });
    picker->setAccessibleNames("Add an insert", "Search effects to add");
    if (auto& hook = pickerHookForTest()) {
        hook(std::move(picker));
        return;
    }
    synth::ui::PopoverOptions options;
    // The mixer panel, which holds the rows' keys. By id: its header would reach this list's every includer.
    for (auto* up = getParentComponent(); up != nullptr; up = up->getParentComponent())
        if (up->getComponentID() == "mixerPanel")
            options.escapeFocus = up;
    synth::ui::launchPopover(std::move(picker), localAreaToGlobal(area), this, std::move(options));
}

// The cable is spliced and the card placed inside one undo record (insertModuleAfterNode). The new module joins the
// macro of its upstream neighbour, or of its downstream one when it lands right after the track source, so a boxed
// chain's box keeps covering every one of its modules.
void MixerInsertList::addModuleAndFocus(const juce::String& moduleTypeName, AddTarget target) {
    juce::Component::SafePointer<MixerInsertList> alive(this); // the add can rebuild the mixer and free this list
    focusNewRow_ = true;
    addModuleAt(moduleTypeName, target);
    if (alive != nullptr)
        alive->focusNewRow_ = false;
}

void MixerInsertList::addModuleAt(const juce::String& moduleTypeName, AddTarget target) {
    if (graph_ == nullptr || undoManager_ == nullptr || macros_ == nullptr || graphEditor_ == nullptr || !isEditable())
        return;
    const auto predecessor = target.predecessor;
    const auto successor = isSet(target.successor)
                               ? target.successor
                               : synth::soleSignalNeighbour(*graph_, predecessor, false, stripNodeId_);
    if (!isSet(predecessor) || !isSet(successor) ||
        (!target.busHead && !target.isAcross() && !cablesInto(*graph_, predecessor, successor)))
        return;
    const auto neighbourUuid =
        nodeUuid(*graph_, target.busHead ? stripNodeId_ : (predecessor == sourceNodeId_ ? successor : predecessor));
    rememberPick(moduleTypeName);
    juce::Component::SafePointer<MixerInsertList> alive(this); // the edit can rebuild the mixer, as in mutateAndNotify
    const auto added = synth::insertModuleAfterNode(
        *graphEditor_, *undoManager_, *macros_, moduleTypeName, predecessor,
        [this, predecessor, successor, neighbourUuid, target](juce::AudioProcessorGraph::NodeID node) {
            const bool spliced = target.busHead      ? synth::spliceInBusHead(*graph_, stripNodeId_, node)
                                 : target.isAcross() ? synth::spliceInInsertAcross(*graph_, target.acrossPredecessors,
                                                                                   target.acrossSuccessors, node)
                                                     : synth::spliceInInsert(*graph_, predecessor, successor, node);
            if (!spliced)
                return false;
            const auto uuid = nodeUuid(*graph_, node);
            if (macros_->findByMember(uuid) == nullptr)
                if (const auto* neighbourMacro = macros_->findByMember(neighbourUuid))
                    macros_->addMember(neighbourMacro->id, uuid);
            // Told here, not after the edit: the edit's own graph change can rebuild the mixer and free this list.
            if (std::exchange(focusNewRow_, false) && onModuleAdded)
                onModuleAdded(node);
            return true;
        },
        // The first insert of an empty bus feeds the strip, so its card trades places with the strip's card and the
        // signal reads left to right on the canvas. Captures no `this`: the edit can rebuild the mixer.
        [editor = graphEditor_, strip = stripNodeId_,
         busHead = target.busHead](juce::AudioProcessorGraph::NodeID node) {
            if (busHead)
                synth::followReorderOnCanvas(*editor, {strip, node}, {node, strip});
        });
    if (isSet(added) && alive != nullptr && onMutated)
        onMutated();
}

int MixerInsertList::rowOfNode(juce::AudioProcessorGraph::NodeID node) const {
    for (int row = 0; row < (int)visible_.size(); ++row)
        if (entries_[(size_t)visible_[(size_t)row]].nodeId == node)
            return row;
    return -1;
}

// The rows lo..hi of one run, in chain order before and after a move of `fromRow` to `toRow`.
std::pair<std::vector<juce::AudioProcessorGraph::NodeID>, std::vector<juce::AudioProcessorGraph::NodeID>>
MixerInsertList::runOrderAround(int fromRow, int toRow) const {
    std::vector<juce::AudioProcessorGraph::NodeID> before;
    for (int row = juce::jmin(fromRow, toRow); row <= juce::jmax(fromRow, toRow); ++row)
        if (const auto* entry = entryForRow(row))
            before.push_back(entry->nodeId);
    auto after = before;
    if (after.size() > 1) {
        if (toRow > fromRow)
            std::rotate(after.begin(), after.begin() + 1, after.end());
        else
            std::rotate(after.rbegin(), after.rbegin() + 1, after.rend());
    }
    return {before, after};
}

} // namespace synth::ui
