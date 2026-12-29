// Concern: MixerInsertList's rows (folding splits included), bypass, accessibility and paint. The mouse, menus and
// mutations are in MixerInsertListEdits.cpp.
#include "MixerInsertList.h"

#include "AppUndoManager.h"
#include "Modules/ModuleBase.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/ReorderDrag/ReorderLiftLook.h"
#include "UI/Mixer/MixerIconColumns.h"
#include "UI/Mixer/MixerRowLookGlide.h"
#include "UI/Mixer/MixerRowRemoveButton.h"
#include "UI/Mixer/MixerRowReveal.h"
#include "UI/Mixer/MixerRowWash.h"
#include "UI/Mixer/MixerRowsMotion.h"
#include "UI/Mixer/MixerSections/MixerSectionViewport.h"
#include "UI/Mixer/MixerStripText.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <set>

namespace synth::ui {
namespace {

using Kind = synth::MixerInsertEntry::Kind;

constexpr double kFoldMs = 180.0;
constexpr double kFlipMs = 220.0;

// The splits a person opened, by the uuid of the node that fans out. View state, so it lives outside every list:
// the column that shows a split is rebuilt after any recorded edit (bypassing one of its paths included), and the
// docked and detached mixers show the same columns.
std::set<juce::String>& openSplits() {
    static std::set<juce::String> open;
    return open;
}

// Path rails take the accent, then the rose hue, alternating, so two neighbouring paths always differ.
juce::Colour pathColour(const synth::theme::Theme& theme, int path) {
    return path % 2 == 0 ? theme.colors.accent : theme.colors.hueRose;
}

} // namespace

void MixerInsertList::resetSplitOpenStateForTest() { openSplits().clear(); }

MixerInsertList::MixerInsertList()
    : lookGlide_(std::make_unique<MixerRowLookGlide>(*this, [this] { placeRows(); })) {
    setComponentID("mixerInsertList");
    setInterceptsMouseClicks(true, true);
    // The mixer panel holds the keys for a row: JUCE would otherwise hand a press here on to the colour dot.
    setMouseClickGrabsKeyboardFocus(false);
    reveal_ = std::make_unique<MixerRowReveal>(
        *this, [this](juce::Point<int> p) { return rowIndexAt(p); }, [this] { placeRows(); });
    wash_ = std::make_unique<MixerRowWash>(*this);
}

MixerInsertList::~MixerInsertList() {
    foldAnimation_.stop(vblank_);
    flipAnimation_.stop(vblank_);
}

void MixerInsertList::configure(juce::AudioProcessorGraph& graph, AppUndoManager& undoManager, synth::MacroSet& macros,
                                GraphEditor& graphEditor) {
    graph_ = &graph;
    undoManager_ = &undoManager;
    macros_ = &macros;
    graphEditor_ = &graphEditor;
}

void MixerInsertList::setEntries(const std::vector<synth::MixerInsertEntry>& entries, bool linear,
                                 juce::AudioProcessorGraph::NodeID sourceNodeId,
                                 juce::AudioProcessorGraph::NodeID stripNodeId,
                                 const std::vector<synth::MixerDanglingEntry>& dangling) {
    foldAnimation_.stop(vblank_);
    flipAnimation_.stop(vblank_);
    flipFrom_.clear();
    lookGlide_->finishNow(); // its rows are keyed by index, and the index space is about to change
    rowDrag_.discard();      // a lifted row cannot outlive the rows it was lifted from
    animatingSplit_ = -1;
    reveal_->reset();
    wash_->reset();
    entries_ = entries;
    dangling_ = dangling;
    linear_ = linear;
    hasSplits_ = std::any_of(entries_.begin(), entries_.end(), [](const auto& e) { return e.kind == Kind::Split; });
    sourceNodeId_ = sourceNodeId;
    stripNodeId_ = stripNodeId;
    endAcrossTarget_.reset();
    for (int i = (int)entries_.size() - 1; i >= 0; --i)
        if (entries_[(size_t)i].depth == 0) {
            if (entries_[(size_t)i].kind == Kind::Split)
                endAcrossTarget_ = afterSplitTarget(i);
            break;
        }
    refreshRows();
}

// ---- Rows ------------------------------------------------------------------------------------------------------

int MixerInsertList::subtreeEnd(int entryIndex) const noexcept {
    const int depth = entries_[(size_t)entryIndex].depth;
    int end = entryIndex + 1;
    while (end < (int)entries_.size() && entries_[(size_t)end].depth > depth)
        ++end;
    return end;
}

bool MixerInsertList::isEntryOpen(int entryIndex) const {
    if (entryIndex == animatingSplit_)
        return true; // its rows stay on screen until a fold lands
    const auto& entry = entries_[(size_t)entryIndex];
    return entry.kind == Kind::Split && openSplits().count(entry.uuid) != 0;
}

void MixerInsertList::rebuildVisibleRows() {
    visible_.clear();
    for (int i = 0; i < (int)entries_.size();) {
        visible_.push_back(i);
        i = entries_[(size_t)i].kind == Kind::Split && !isEntryOpen(i) ? subtreeEnd(i) : i + 1;
    }
    // A not-connected row sits after the last row on screen that begins at or before the chain row it hangs off (a
    // folded split stands in for the paths it hides).
    danglingSlot_.clear();
    for (const auto& d : dangling_) {
        int slot = -1;
        for (int v = 0; v < (int)visible_.size() && visible_[(size_t)v] <= d.anchorRow; ++v)
            slot = v;
        danglingSlot_.push_back(slot);
    }
}

bool MixerInsertList::danglingWithin(int first, int last) const noexcept {
    return std::any_of(danglingSlot_.begin(), danglingSlot_.end(), [&](int s) { return s >= first && s < last; });
}

const synth::MixerInsertEntry* MixerInsertList::entryForRow(int rowIndex) const noexcept {
    return rowIndex >= 0 && rowIndex < (int)visible_.size() ? &entries_[(size_t)visible_[(size_t)rowIndex]] : nullptr;
}

// A row under the split that is folding or opening is as tall as that split's paths show right now.
int MixerInsertList::rowHeight(int rowIndex) const {
    if (animatingSplit_ >= 0 && rowIndex >= 0 && rowIndex < (int)visible_.size()) {
        const int entry = visible_[(size_t)rowIndex];
        if (entry > animatingSplit_ && entry < subtreeEnd(animatingSplit_))
            return juce::roundToInt((float)kRowHeight * animatingAmount_);
    }
    return kRowHeight;
}

// The not-connected rows that sit above row `rowIndex` take their own height in the stack.
int MixerInsertList::rowTop(int rowIndex) const {
    int top = 0;
    for (int i = 0; i < rowIndex && i < (int)visible_.size(); ++i)
        top += rowHeight(i);
    const int limit = juce::jmin(rowIndex, (int)visible_.size());
    for (int slot : danglingSlot_)
        if (slot < limit)
            top += kRowHeight;
    return top;
}

juce::Rectangle<int> MixerInsertList::getDanglingBounds(int index) const {
    if (index < 0 || index >= (int)dangling_.size())
        return {};
    const int slot = danglingSlot_[(size_t)index];
    int nth = 0;
    for (int j = 0; j < index; ++j)
        nth += danglingSlot_[(size_t)j] == slot ? 1 : 0;
    const int top = slot < 0 ? 0 : rowTop(slot) + rowHeight(slot);
    return getLocalBounds().withY(top + nth * kRowHeight).withHeight(kRowHeight);
}

int MixerInsertList::danglingIndexAt(juce::Point<int> position) const {
    for (int i = 0; i < (int)dangling_.size(); ++i)
        if (getDanglingBounds(i).contains(position))
            return i;
    return -1;
}

juce::String MixerInsertList::describeDangling(int index) const {
    if (index < 0 || index >= (int)dangling_.size())
        return {};
    const auto& d = dangling_[(size_t)index];
    return d.name + ", not connected" + (d.bypassed ? ", bypassed" : "");
}

// The listed rows, or the "No inserts" placeholder when there are none and nothing to add either.
int MixerInsertList::listedRowsHeight() const {
    if (visible_.empty() && dangling_.empty())
        return hasAddRow() ? 0 : kRowHeight;
    return rowTop((int)visible_.size());
}

int MixerInsertList::contentHeight() const { return listedRowsHeight() + (hasAddRow() ? kRowHeight : 0); }

bool MixerInsertList::isSplitRow(int rowIndex) const noexcept {
    const auto* entry = entryForRow(rowIndex);
    return entry != nullptr && entry->kind == Kind::Split;
}

bool MixerInsertList::isSplitOpen(int rowIndex) const noexcept {
    const auto* entry = entryForRow(rowIndex);
    return entry != nullptr && entry->kind == Kind::Split && openSplits().count(entry->uuid) != 0;
}

int MixerInsertList::getParentSplitRow(int rowIndex) const noexcept {
    const auto* entry = entryForRow(rowIndex);
    if (entry == nullptr || entry->depth == 0)
        return -1;
    for (int row = rowIndex - 1; row >= 0; --row) {
        const auto* candidate = entryForRow(row);
        if (candidate->kind == Kind::Split && candidate->depth == entry->depth - 1)
            return row;
    }
    return -1;
}

// Opening adds the paths' rows at zero height and grows them; folding shrinks them, then drops them. Either way the
// column re-reads the list's height each frame, so the rows below slide rather than jump.
void MixerInsertList::setSplitOpen(int rowIndex, bool open) {
    const auto* entry = entryForRow(rowIndex);
    if (entry == nullptr || entry->kind != Kind::Split || isSplitOpen(rowIndex) == open)
        return;
    const int entryIndex = visible_[(size_t)rowIndex];
    const auto uuid = entry->uuid;
    foldAnimation_.stop(vblank_);
    if (open)
        openSplits().insert(uuid);
    else
        openSplits().erase(uuid);

    const bool animate = isShowing() && !animationsOff();
    if (!animate) {
        animatingSplit_ = -1;
        refreshRows();
        notifyHeightChanged();
        return;
    }
    animatingSplit_ = entryIndex;
    animatingOpen_ = open;
    animatingAmount_ = open ? 0.0f : 1.0f;
    refreshRows();
    foldAnimation_.start(
        vblank_, kFoldMs, easeOutCubic,
        [this](float t) {
            animatingAmount_ = animatingOpen_ ? t : 1.0f - t;
            resized();
            repaint();
            notifyHeightChanged();
        },
        [this] {
            animatingSplit_ = -1;
            refreshRows();
            notifyHeightChanged();
        });
}

void MixerInsertList::notifyHeightChanged() {
    if (onPreferredHeightChanged)
        onPreferredHeightChanged();
}

void MixerInsertList::refreshRows() {
    rebuildVisibleRows();
    rebuildRowAccessibilityProxies();
    rebuildBypassButtons();
    resized();
    repaint();
}

bool MixerInsertList::isSplitBypassed(int entryIndex) const {
    bool any = false;
    for (int i = entryIndex + 1; i < subtreeEnd(entryIndex); ++i) {
        const auto& entry = entries_[(size_t)i];
        if (entry.kind != Kind::Module)
            continue;
        if (!entry.bypassed)
            return false;
        any = true;
    }
    return any;
}

// "Split into 2 paths", then one line per path naming its modules in order (a nested split's modules included).
juce::String MixerInsertList::splitTooltip(int entryIndex) const {
    const auto& split = entries_[(size_t)entryIndex];
    std::vector<juce::StringArray> paths((size_t)juce::jmax(0, split.pathCount));
    int path = -1;
    for (int i = entryIndex + 1; i < subtreeEnd(entryIndex); ++i) {
        const auto& entry = entries_[(size_t)i];
        if (entry.depth == split.depth + 1)
            path = entry.path;
        if (entry.kind == Kind::Module && path >= 0 && path < (int)paths.size())
            paths[(size_t)path].add(entry.name);
    }
    juce::String text = "Split into " + juce::String(split.pathCount) + " paths";
    for (size_t p = 0; p < paths.size(); ++p)
        text << "\nPath " << juce::String((int)p + 1) << ": "
             << (paths[p].isEmpty() ? juce::String("dry, no effects") : paths[p].joinIntoString(", "));
    return text;
}

juce::Rectangle<int> MixerInsertList::splitIconBounds(int rowIndex) const {
    const auto* entry = entryForRow(rowIndex);
    if (entry == nullptr)
        return {};
    const int x = 2 + entry->depth * kIndent + kArrowWidth;
    return {x, rowTop(rowIndex), kSplitIconWidth, rowHeight(rowIndex)};
}

// ---- Bypass ----------------------------------------------------------------------------------------------------

// Rebuilt wholesale with the proxies: the row count and every row's identity can both change on one edit or fold, and
// a button's title and tooltip carry the row's name and bypass state. The tooltip is computed when shown, so a rebound
// key shows up without a rebuild.
void MixerInsertList::rebuildBypassButtons() {
    bypassButtons_.clear();
    showButtons_.clear();
    removeButtons_.clear();
    for (int i = 0; i < (int)visible_.size(); ++i)
        addRowButtons(i, entries_[(size_t)visible_[(size_t)i]]);
}

// One slot per row in each vector, null where the row has no such button. A press never takes the keys (the panel
// does, for the row); Tab still reaches each.
void MixerInsertList::addRowButtons(int rowIndex, const synth::MixerInsertEntry& entry) {
    std::unique_ptr<TrackShowModuleButton> show;
    std::unique_ptr<MixerRowRemoveButton> remove;
    std::unique_ptr<MixerIconButton> bypass;
    const auto add = [this](juce::Button& button) {
        button.setMouseClickGrabsKeyboardFocus(false);
        button.getProperties().set(mixer_columns::kRowIconProperty, true);
        addAndMakeVisible(button);
    };
    if (entry.kind == Kind::Module) {
        show = std::make_unique<TrackShowModuleButton>();
        show->setTexts("Show " + entry.name + " on canvas",
                       "Show " + entry.name + " on the canvas: selects its card there and brings it into view");
        show->onClick = [this, uuid = entry.uuid] {
            if (onFocusModule)
                onFocusModule(uuid);
        };
        add(*show);
        if (isEditable()) {
            remove = std::make_unique<MixerRowRemoveButton>();
            remove->setSubject(entry.name);
            remove->onClick = [this, rowIndex] {
                pressFromButton(rowIndex);
                removeRow(rowIndex);
            };
            add(*remove);
        }
    }
    if (entry.kind != Kind::DryPath) { // nothing to bypass: the slot keeps the buttons indexed by row
        const bool bypassed = entry.kind == Kind::Split ? isSplitBypassed(visible_[(size_t)rowIndex]) : entry.bypassed;
        bypass = std::make_unique<MixerIconButton>("mixerInsertBypass");
        bypass->setIcon(synth::theme::Icon::ModuleBypass);
        bypass->setToggleState(bypassed, juce::dontSendNotification);
        bypass->setTitle(entry.name + " bypass, " + (bypassed ? "on" : "off"));
        bypass->tooltipProvider = [this, rowIndex] { return bypassTooltip(rowIndex); };
        bypass->onClick = [this, rowIndex] {
            if (bypassButtons_[(size_t)rowIndex]->hasKeyboardFocus(false))
                pressFromButton(rowIndex); // the rebuild would drop the keys onto the colour dot
            toggleBypassForRow(rowIndex);
        };
        add(*bypass);
    }
    showButtons_.push_back(std::move(show));
    removeButtons_.push_back(std::move(remove));
    bypassButtons_.push_back(std::move(bypass));
}

void MixerInsertList::pressFromButton(int rowIndex) {
    if (onRowPressed)
        onRowPressed(rowIndex, true);
}

int MixerInsertList::rowNameTrim(int rowIndex) const {
    const auto* entry = entryForRow(rowIndex);
    if (entry == nullptr)
        return 0;
    return juce::roundToInt(reveal_->amount(rowIndex) * (float)rowButtonsWidth(*entry));
}

int MixerInsertList::getRowNameRightForTest(int rowIndex) const { return getWidth() - rowNameTrim(rowIndex); }

float MixerInsertList::getRowRevealForTest(int rowIndex) const { return reveal_->amount(rowIndex); }

juce::String MixerInsertList::bypassTooltip(int rowIndex) const {
    const auto* entry = entryForRow(rowIndex);
    if (entry == nullptr)
        return {};
    juce::String base;
    if (entry->kind == Kind::Split)
        base = isSplitBypassed(visible_[(size_t)rowIndex]) ? "Turn every path back on" : "Bypass every path";
    else
        base = entry->bypassed ? "Turn " + entry->name + " back on" : "Bypass " + entry->name;
    return formatShortcutHint(base, bypassShortcutText ? bypassShortcutText() : juce::String());
}

// The modules a bypass of the row reaches: its own, every one under a split row, and so for each row of the selection
// it is in (an open split and its own rows name the same modules, each once).
std::vector<int> MixerInsertList::bypassableEntries(int rowIndex) const {
    std::set<int> found;
    const auto [first, last] = wash_->rowsActedOn(rowIndex);
    for (int row = first; row <= last; ++row) {
        const int entryIndex = visible_[(size_t)row];
        const bool isSplit = entries_[(size_t)entryIndex].kind == Kind::Split;
        for (int i = entryIndex; i < (isSplit ? subtreeEnd(entryIndex) : entryIndex + 1); ++i)
            if (entries_[(size_t)i].kind == Kind::Module)
                found.insert(i);
    }
    return {found.begin(), found.end()};
}

// Every row of a selection takes the state this row turns to.
// The module's own bypass parameter is part of the graph state, so one captured before/after pair is a complete
// undo step -- for a split row too, which flips every module under it inside that one pair. The change reaches the
// canvas card through the parameter itself; onMutated refreshes every mixer view. The rebuild it triggers destroys
// this list, so nothing may touch it afterwards.
void MixerInsertList::toggleBypassForRow(int rowIndex) {
    const auto* row = entryForRow(rowIndex);
    if (row == nullptr || graph_ == nullptr || undoManager_ == nullptr)
        return;
    const bool target = row->kind == Kind::Split ? !isSplitBypassed(visible_[(size_t)rowIndex]) : !row->bypassed;

    std::vector<std::pair<int, ModuleBase*>> modules;
    for (const int i : bypassableEntries(rowIndex)) {
        const auto& entry = entries_[(size_t)i];
        auto* node = graph_->getNodeForId(entry.nodeId);
        if (auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr)
            modules.emplace_back(i, module);
    }
    if (modules.empty())
        return;
    const auto looksBefore = drawnRowLooks();
    undoManager_->captureBeforeState(*graph_);
    for (auto& [index, module] : modules)
        module->setBypassed(target);
    undoManager_->pushSnapshotFromCapture(*graph_);
    // The rows read right even where nothing rebuilds the list afterwards (a bare list in a test).
    for (auto& [index, module] : modules)
        entries_[(size_t)index].bypassed = module->isBypassed();
    startLookGlide(looksBefore, true); // the dim eases to its new look, it does not pop
    refreshRows();
    if (onMutated)
        onMutated();
}

void MixerInsertList::rebuildRowAccessibilityProxies() {
    // Rebuilt wholesale on every setEntries() and fold (same idiom as MixerSendList::rebuildKnobs()) rather than diffed
    // in place -- the row count and every row's identity can both change on a single insert/remove/reorder/fold, and
    // this list is never large enough for the rebuild itself to matter.
    rowProxies_.clear();
    for (int i = 0; i < (int)visible_.size(); ++i) {
        const int entryIndex = visible_[(size_t)i];
        const auto& entry = entries_[(size_t)entryIndex];
        auto proxy = std::make_unique<RowAccessibilityProxy>();
        // An overlay purely for accessibility -- mouseDown() above still owns every real
        // click via rowIndexAt()/hit-testing on `this`, unchanged.
        proxy->setInterceptsMouseClicks(false, false);
        if (entry.kind == Kind::DryPath)
            proxy->setTitle("Path " + juce::String(entry.path + 1) + ": dry, no effects");
        else if (entry.kind == Kind::Split)
            proxy->setTitle("Split into " + juce::String(entry.pathCount) + " paths, " +
                            (isEntryOpen(entryIndex) ? "open" : "folded") +
                            (isSplitBypassed(entryIndex) ? ", bypassed" : ""));
        else
            proxy->setTitle(entry.bypassed ? entry.name + ", bypassed" : entry.name);
        addAndMakeVisible(*proxy);
        rowProxies_.push_back(std::move(proxy));
    }
    danglingProxies_.clear();
    for (int i = 0; i < (int)dangling_.size(); ++i) {
        auto proxy = std::make_unique<RowAccessibilityProxy>();
        proxy->setInterceptsMouseClicks(false, false);
        proxy->setTitle(describeDangling(i));
        addAndMakeVisible(*proxy);
        danglingProxies_.push_back(std::move(proxy));
    }
    if (hasAddRow()) {
        auto proxy = std::make_unique<RowAccessibilityProxy>();
        proxy->setInterceptsMouseClicks(false, false);
        proxy->setTitle(addRowName());
        addAndMakeVisible(*proxy);
        rowProxies_.push_back(std::move(proxy));
    }
}

// What a screen reader says for the "+ Insert" row: after a trailing split it says the add goes behind the paths.
juce::String MixerInsertList::addRowName() const {
    return endTarget().isAcross() ? "Add an insert after all paths" : "Add an insert";
}

std::vector<juce::String> MixerInsertList::entryKeys() const {
    std::vector<juce::String> keys;
    for (const auto& entry : entries_)
        keys.push_back(MixerRowsMotion::insertKey(entry));
    for (const auto& d : dangling_)
        keys.push_back(MixerRowsMotion::danglingKey(d));
    return keys;
}

std::vector<ExitEnterListRow> MixerInsertList::motionRows() const {
    std::vector<ExitEnterListRow> rows;
    for (size_t i = 0; i < visible_.size(); ++i) {
        const auto bounds = getRowBounds((int)i);
        rows.push_back({MixerRowsMotion::insertKey(entries_[(size_t)visible_[i]]), (float)bounds.getY(),
                        (float)bounds.getHeight()});
    }
    for (int i = 0; i < (int)dangling_.size(); ++i) {
        const auto bounds = getDanglingBounds(i);
        rows.push_back(
            {MixerRowsMotion::danglingKey(dangling_[(size_t)i]), (float)bounds.getY(), (float)bounds.getHeight()});
    }
    std::sort(rows.begin(), rows.end(),
              [](const ExitEnterListRow& a, const ExitEnterListRow& b) { return a.start < b.start; });
    return rows;
}

juce::Rectangle<int> MixerInsertList::getRowBounds(int rowIndex) const {
    if (isAddRow(rowIndex))
        return getLocalBounds().withY(listedRowsHeight()).withHeight(kRowHeight);
    if (rowIndex < 0 || rowIndex >= (int)visible_.size())
        return {};
    return getLocalBounds().withY(rowTop(rowIndex)).withHeight(rowHeight(rowIndex));
}

void MixerInsertList::setFocusedRow(int rowIndex) {
    focusedRow_ = rowIndex >= 0 && rowIndex < getRowCount() ? rowIndex : -1;
    reveal_->setFocusedRow(focusedRow_);
    if (focusedRow_ >= 0)
        if (auto* viewport = findParentComponentOfClass<MixerSectionViewport>()) {
            const auto row = getRowBounds(focusedRow_);
            viewport->revealRange(row.getY(), row.getBottom());
        }
}

juce::String MixerInsertList::describeRow(int rowIndex) const {
    if (isAddRow(rowIndex))
        return addRowName();
    const auto* entry = entryForRow(rowIndex);
    if (entry == nullptr)
        return {};
    const auto prefix = "Insert " + juce::String(rowIndex + 1) + ", ";
    if (entry->kind == Kind::DryPath)
        return prefix + "path " + juce::String(entry->path + 1) + ": dry, no effects";
    if (entry->kind == Kind::Split) {
        const int entryIndex = visible_[(size_t)rowIndex];
        return prefix + "split into " + juce::String(entry->pathCount) + " paths, " +
               (isEntryOpen(entryIndex) ? "open" : "folded") + (isSplitBypassed(entryIndex) ? ", bypassed" : "");
    }
    return prefix + entry->name + (entry->depth > 0 ? ", path " + juce::String(entry->path + 1) : juce::String()) +
           (entry->bypassed ? ", bypassed" : "");
}

juce::String MixerInsertList::getRowUuid(int rowIndex) const {
    const auto* entry = entryForRow(rowIndex);
    return entry != nullptr && entry->kind == Kind::Module ? entry->uuid : juce::String();
}

juce::String MixerInsertList::getRowKey(int rowIndex) const {
    const auto* entry = entryForRow(rowIndex);
    return entry != nullptr ? MixerRowsMotion::insertKey(*entry) : juce::String();
}

juce::String MixerInsertList::getTooltip() {
    return tooltipAt(pointer_.x >= 0 ? pointer_ : synth::ui::pointerIn(*this));
}

juce::String MixerInsertList::tooltipAt(juce::Point<int> mouse) const {
    if (const auto gap = gapTargetAt(mouse))
        return !gap->isAcross()   ? "Add an effect here"
               : gap->behindPaths ? "Add an effect after all paths"
                                  : "Add an effect before all paths";
    if (const int d = danglingIndexAt(mouse); d >= 0)
        return dangling_[(size_t)d].name + " is not connected, so it is not in the sound: double-click to show it on "
                                           "the canvas";
    const int row = rowIndexAt(mouse);
    if (isAddRow(row))
        return endAcrossTarget_.has_value() && endTarget().isAcross() ? "Add an effect after all paths"
                                                                      : "Add an effect at the end of this chain";
    if (const auto* entry = entryForRow(row)) {
        if (entry->kind == Kind::DryPath)
            return "Path " + juce::String(entry->path + 1) + " is wired straight through: click to add an effect to it";
        if (entry->kind == Kind::Split)
            return splitIconBounds(row).contains(mouse) ? juce::String("Split") : splitTooltip(visible_[(size_t)row]);
        if (!isEditable())
            return entry->name + ": a branching chain, edit it on the canvas";
        return entry->name + ": drag to reorder, double-click to show it on the canvas, right-click for more" +
               (rowKeysText ? "\n" + rowKeysText() : juce::String());
    }
    if (!isEditable())
        return "A branching chain: edit it on the canvas";
    return "Insert chain";
}

int MixerInsertList::getPreferredHeight() const noexcept { return contentHeight(); }

int MixerInsertList::rowButtonsWidth(const synth::MixerInsertEntry& entry) const noexcept {
    juce::ignoreUnused(entry); // every row keeps its bypass in the same column, left of the show and delete ones
    return 2 * mixer_columns::kToggleColumnWidth + mixer_columns::kShowColumnWidth;
}

int MixerInsertList::rowIndexAt(juce::Point<int> position) const {
    if (position.y < 0)
        return -1;
    for (int i = 0; i < (int)visible_.size(); ++i) {
        const int top = rowTop(i);
        if (position.y >= top && position.y < top + rowHeight(i))
            return i;
    }
    if (hasAddRow() && position.y >= listedRowsHeight() && position.y < listedRowsHeight() + kRowHeight)
        return getAddRowIndex();
    return -1;
}

// ---- Paint -----------------------------------------------------------------------------------------------------

// One row, drawn at its place in the drag (its static slot when nothing is being reordered).
void MixerInsertList::paintRow(juce::Graphics& g, int i, float lift) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto text = theme.colors.textPrimary;
    const auto muted = wash_->readable(theme.colors.textMuted, i);
    const auto disabled = theme.colors.textDisabled;
    const int entryIndex = visible_[(size_t)i];
    const auto& entry = entries_[(size_t)entryIndex];
    const auto row = drawBounds(i);
    if (row.getHeight() <= 0)
        return;
    juce::Graphics::ScopedSaveState clip(g);
    const float flipDim = kindFlipDimFor(entry.uuid);
    const float rowAlpha = lookGlide_->alphaFor(i);
    if (entry.kind == Kind::Module && isKindFlipRunning())
        g.addTransform(juce::AffineTransform::translation(0.0f, flipOffsetFor(entry.uuid, (float)row.getY())));
    g.reduceClipRegion(row);
    // A growing row reveals from the top: lay it out at full height and let the clip show what fits.
    auto full = row.withHeight(kRowHeight);
    wash_->paint(g, i, full);
    paintReorderLift(g, full.toFloat(), lift, theme.colors.surfaceHi, theme.colors.accent);
    for (int level = 1; level <= entry.depth; ++level) {
        // One rail per level, in the colour of the path this row sits on at that level.
        int path = entry.path;
        if (level < entry.depth)
            for (int j = entryIndex - 1; j >= 0; --j)
                if (entries_[(size_t)j].depth == level) {
                    path = entries_[(size_t)j].path;
                    break;
                }
        g.setColour(pathColour(theme, path).withAlpha(0.6f));
        g.fillRect(2 + (level - 1) * kIndent + 4, full.getY(), 2, kRowHeight);
    }
    auto content = full.withTrimmedLeft(2 + entry.depth * kIndent).withTrimmedRight(rowNameTrim(i));
    if (entry.kind == Kind::Split) {
        const float openness = entryIndex == animatingSplit_ ? animatingAmount_ : (isEntryOpen(entryIndex) ? 1.f : 0.f);
        auto arrow = content.removeFromLeft(kArrowWidth).toFloat().withSizeKeepingCentre(7.0f, 7.0f);
        synth::theme::paintDisclosureChevron(g, arrow, openness, theme, false);
        auto iconArea = content.removeFromLeft(kSplitIconWidth).toFloat().reduced(1.0f, 2.0f);
        auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
        if (const auto* icon = lf != nullptr ? lf->peekIcon(synth::theme::Icon::MixerSplit) : nullptr)
            icon->drawWithin(g, iconArea, juce::RectanglePlacement::centred, 1.0f);
        g.setColour(text.interpolatedWith(disabled, lookGlide_->dimFor(i, isSplitBypassed(entryIndex) ? 1.0f : 0.0f))
                        .withMultipliedAlpha(rowAlpha));
        g.drawText(entry.name, content.reduced(2, 0), juce::Justification::centredLeft, true);
    } else if (entry.kind == Kind::DryPath) {
        g.setColour(muted);
        g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::italic)));
        g.drawText(entry.name, content.withTrimmedLeft(kArrowWidth).reduced(2, 0), juce::Justification::centredLeft,
                   true);
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
    } else {
        const auto name = text.interpolatedWith(disabled, lookGlide_->dimFor(i, entry.bypassed ? 1.0f : 0.0f))
                              .interpolatedWith(disabled, flipDim);
        if (flipDim > 0.5f)
            g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::italic)));
        // A rename an undo glides: the old name fades out as the new one fades in.
        const float oldWeight = lookGlide_->oldNameWeightFor(i);
        g.setColour(name.withMultipliedAlpha(rowAlpha * (1.0f - oldWeight)));
        g.drawText(entry.name, content.reduced(2, 0), juce::Justification::centredLeft, true);
        if (oldWeight > 0.0f) {
            g.setColour(name.withMultipliedAlpha(rowAlpha * oldWeight));
            g.drawText(lookGlide_->oldNameFor(i), content.reduced(2, 0), juce::Justification::centredLeft, true);
        }
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
    }
}

std::vector<MixerRowLook> MixerInsertList::drawnRowLooks() const { return lookGlide_->drawn(rowLooks()); }

bool MixerInsertList::startLookGlide(const std::vector<MixerRowLook>& before, bool dimOnly) {
    const auto resting = rowLooks();
    // The rebuild replaced the list under the pointer: a row whose icons were out keeps them, never a blink.
    for (int i = 0; i < (int)resting.size(); ++i)
        for (const auto& old : before)
            if (old.key == resting[(size_t)i].key && old.reveal > 0.5f)
                reveal_->snapShown(i);
    return lookGlide_->start(before, resting, dimOnly);
}

// The rows as they rest now; an undo glides the next list's rows from the drawn version of these.
std::vector<MixerRowLook> MixerInsertList::rowLooks() const {
    std::vector<MixerRowLook> looks;
    looks.reserve(visible_.size());
    for (int i = 0; i < (int)visible_.size(); ++i) {
        const int entryIndex = visible_[(size_t)i];
        const auto& entry = entries_[(size_t)entryIndex];
        const bool dimmed = entry.kind == Kind::Split ? isSplitBypassed(entryIndex) : entry.bypassed;
        looks.push_back({MixerRowsMotion::insertKey(entry), (float)rowTop(i), dimmed ? 1.0f : 0.0f, entry.name,
                         reveal_->amount(i)});
    }
    return looks;
}

// ---- Joining and leaving the chain -----------------------------------------------------------------------------

void MixerInsertList::startKindFlip(const std::vector<ExitEnterListRow>& flips) {
    flipAnimation_.stop(vblank_);
    flipFrom_.clear();
    for (const auto& flip : flips)
        flipFrom_[flip.key] = flip.start;
    if (flipFrom_.empty())
        return;
    flipAmount_ = 0.0f;
    flipAnimation_.start(
        vblank_, kFlipMs, easeOutCubic,
        [this](float t) {
            flipAmount_ = t;
            repaint();
        },
        [this] {
            flipFrom_.clear();
            flipAmount_ = 1.0f;
            repaint();
        });
    repaint();
}

void MixerInsertList::setKindFlipAmountForTest(float t) {
    flipAmount_ = t;
    if (t >= 1.0f)
        flipFrom_.clear();
    repaint();
}

float MixerInsertList::kindFlipDimFor(const juce::String& uuid) const {
    if (flipFrom_.count(uuid) == 0)
        return 0.0f;
    const bool nowDangling = std::any_of(dangling_.begin(), dangling_.end(),
                                         [&](const synth::MixerDanglingEntry& d) { return d.uuid == uuid; });
    return nowDangling ? flipAmount_ : 1.0f - flipAmount_;
}

// How far the row is drawn from where it stands now: the whole way as the flip begins, none once it lands.
float MixerInsertList::flipOffsetFor(const juce::String& uuid, float top) const {
    const auto it = flipFrom_.find(uuid);
    return it == flipFrom_.end() ? 0.0f : (1.0f - flipAmount_) * (it->second - top);
}

// A module that leads nowhere: its name dimmed and italic with "not connected" after it, and a dashed rail where a
// chain row has its solid one, so it reads as hanging off the row above rather than as part of the sound.
void MixerInsertList::paintDangling(juce::Graphics& g, int index) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& d = dangling_[(size_t)index];
    const auto row = getDanglingBounds(index);
    const bool flipping = flipFrom_.count(d.uuid) != 0;
    const float dim = flipping ? kindFlipDimFor(d.uuid) : 1.0f;
    const float railAlpha = dim;
    juce::Graphics::ScopedSaveState state(g);
    if (flipping)
        g.addTransform(juce::AffineTransform::translation(0.0f, flipOffsetFor(d.uuid, (float)row.getY())));
    const int anchorDepth =
        d.anchorRow >= 0 && d.anchorRow < (int)entries_.size() ? entries_[(size_t)d.anchorRow].depth : 0;
    const int level = anchorDepth + d.depth;
    g.setColour(theme.colors.textDisabled.withMultipliedAlpha(railAlpha));
    for (int y = row.getY() + 1; y < row.getBottom(); y += 6)
        g.fillRect((level - 1) * kIndent + 6, y, 2, juce::jmin(3, row.getBottom() - y));
    auto content = row.withTrimmedLeft(2 + level * kIndent).withTrimmedRight(2);
    g.setColour(theme.colors.textPrimary.interpolatedWith(theme.colors.textDisabled, dim));
    g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::italic)));
    g.drawText(d.name, content.reduced(2, 0), juce::Justification::centredLeft, true);
    const int nameWidth = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), d.name);
    const auto caption = content.reduced(2, 0).withTrimmedLeft(nameWidth + 6);
    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    if (caption.getWidth() >= juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), "not connected")) {
        g.setColour(readableOnStrip(*this, theme.colors.textMuted).withMultipliedAlpha(railAlpha));
        g.drawText("not connected", caption, juce::Justification::centredLeft, true);
    }
    g.setFont(juce::Font(juce::FontOptions(12.0f)));
}

void MixerInsertList::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);

    g.setFont(juce::Font(juce::FontOptions(12.0f)));
    if (visible_.empty() && dangling_.empty() && !hasAddRow()) {
        // The note a section with nothing to show paints (MixerEmptySectionNote), so it reads like "No sends".
        g.setColour(theme.colors.textDisabled);
        g.setFont(juce::Font(juce::FontOptions(10.5f)));
        g.drawText("No inserts", getLocalBounds().removeFromTop(kRowHeight).reduced(4, 0),
                   juce::Justification::centredLeft, true);
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
    }
    // The lifted row is drawn last, so it sits over the rows gliding past it.
    const int lifted = liftedRow();
    for (int i = 0; i < (int)visible_.size(); ++i)
        if (i != lifted)
            paintRow(g, i, 0.0f);
    if (lifted >= 0)
        paintRow(g, lifted, rowDrag_.animator().getLift());
    for (int i = 0; i < (int)dangling_.size(); ++i)
        paintDangling(g, i);
    const auto accent = theme.colors.accent;
    if (hasAddRow()) {
        g.setColour(accent);
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawText("+ Insert", getRowBounds(getAddRowIndex()).reduced(4, 0), juce::Justification::centredLeft, true);
    }
    if (hoverGap_ >= 0) {
        // The line between the two rows, with a "+" in the middle: an add lands right there.
        const int y = hoverGap_ < (int)visible_.size() ? rowTop(hoverGap_) : listedRowsHeight();
        const auto line = juce::Rectangle<int>(4, y - 1, getWidth() - mixer_columns::kToggleColumnWidth - 8, 2);
        g.setColour(accent);
        g.fillRect(line);
        const auto dot = juce::Rectangle<float>(14.0f, 14.0f).withCentre(line.getCentre().toFloat());
        g.fillEllipse(dot);
        g.setColour(theme.colors.bg0);
        g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
        g.drawText("+", dot.translated(0.0f, -0.5f), juce::Justification::centred, false);
    }
}

void MixerInsertList::resized() { placeRows(); }

// Every proxy and bypass button follows its row's drawn place, so a lifted row carries its controls along. Runs on
// each frame of a drag: a setBounds to the same bounds is free.
void MixerInsertList::placeRows() {
    for (int i = 0; i < (int)rowProxies_.size(); ++i)
        rowProxies_[(size_t)i]->setBounds(drawBounds(i)); // the last one is "+ Insert" when there is one
    for (int i = 0; i < (int)danglingProxies_.size(); ++i)
        danglingProxies_[(size_t)i]->setBounds(getDanglingBounds(i));
    const int lifted = liftedRow();
    for (int i = 0; i < (int)bypassButtons_.size(); ++i) {
        const auto row = drawBounds(i);
        auto columns = row.withHeight(kRowHeight);
        const auto removeColumn = columns.removeFromRight(mixer_columns::kToggleColumnWidth);
        const auto showColumn = columns.removeFromRight(mixer_columns::kShowColumnWidth);
        const auto bypassColumn = columns.removeFromRight(mixer_columns::kToggleColumnWidth);
        const float shown = reveal_->amount(i);
        const auto place = [&](juce::Button* button, juce::Rectangle<int> bounds, float alpha) {
            if (button == nullptr)
                return;
            button->setBounds(bounds);
            button->setAlpha(lookGlide_->alphaFor(i) * alpha);
            button->setVisible(row.getHeight() >= kRowHeight / 2);
            if (i == lifted)
                button->toFront(false);
        };
        place(bypassButtons_[(size_t)i].get(), bypassColumn.reduced(1), shown);
        place(showButtons_[(size_t)i].get(), showColumn.reduced(0, 1), shown);
        place(removeButtons_[(size_t)i].get(), removeColumn.reduced(1), shown);
    }
    repaint();
}

juce::Button* MixerInsertList::getRemoveButtonForTest(int rowIndex) const {
    return rowIndex >= 0 && rowIndex < (int)removeButtons_.size() ? removeButtons_[(size_t)rowIndex].get() : nullptr;
}

} // namespace synth::ui
