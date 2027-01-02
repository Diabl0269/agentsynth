#include "PortConnectionsPanel.h"

#include "AudioEngine/AudioEngine.h"
#include "Modules/MacroControlModule.h"
#include "PortAllCablesRow.h"
#include "PortPanelController.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Graph/ModDot/ModDotPalette.h"
#include "UI/Graph/ModDot/ModDotPanelLaunch.h"
#include "UI/Graph/ModDot/ModSourceRowWiring.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/ModuleViews/ModCurve/ModCurvePopover.h"
#include <algorithm>

namespace synth::ui {

namespace {
SplitButtonHalfSpec addConnectionHalf() {
    return {ModDotGlyph::List, "Add destination", "Add destination", "Add destination, search open",
            "Search for a jack or knob to connect to"};
}
SplitButtonHalfSpec pickOnCanvasHalf() {
    return {ModDotGlyph::Crosshair, "Pick on canvas", "Pick on canvas", "Pick on canvas, on",
            "Click the jack, knob or module to connect to on the canvas. Esc stops"};
}
} // namespace

// The rows live in a holder inside a viewport so a jack with a long fan-out scrolls instead of outgrowing the screen;
// the outline of a row an undo brought back is drawn over them.
class PortConnectionsPanel::RowsHolder final : public juce::Component {
public:
    std::vector<std::pair<juce::Rectangle<int>, float>> outlines;

    void paintOverChildren(juce::Graphics& g) override {
        const auto p = modDotPaletteFor(*this);
        for (const auto& [bounds, alpha] : outlines) {
            g.setColour(p.accent.withAlpha(alpha));
            g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), p.radius, 1.0f);
        }
    }
};

PortConnectionsPanel::PortConnectionsPanel(GraphEditor& editor, PortPanelController& controller, PortRef port)
    : editor_(editor)
    , controller_(&controller)
    , port_(port)
    , holder_(std::make_unique<RowsHolder>())
    , split_(addConnectionHalf(), pickOnCanvasHalf(), "Add a connection")
    , disconnectAll_(ModDotLinkButton::IconOnly{}, "Disconnect all connections", ModDotGlyph::Unlink)
    , deletePort_("Delete port", "Delete port")
    , searchPage_(std::make_unique<PortTargetSearchPage>(portTitle(editor, port)))
    , updater_(this)
    , pageUpdater_(this) {
    ownTitle_ = portTitle(editor_, port_);
    setComponentID("portConnectionsPanel");
    setWantsKeyboardFocus(true); // a fallback target: Esc still reaches the panel when it has no row to hold the keys
    setTitle(ownTitle_ + " connections");
    viewport_.setViewedComponent(holder_.get(), false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setScrollBarThickness(kScrollBar);
    viewport_.setWantsKeyboardFocus(false);
    addAndMakeVisible(listLayer_);
    listLayer_.addAndMakeVisible(viewport_);
    listLayer_.addAndMakeVisible(split_);
    addAllCablesRowIfMacroOutput();
    split_.leftHalf().onClick = [this] { setSearchOpen(true); };
    split_.rightHalf().onClick = [this] { togglePick(); };
    disconnectAll_.onClick = [this] { disconnectEverything(); };
    listLayer_.addChildComponent(disconnectAll_);
    if (const auto owner = editor_.getMacroController().macroPortOwnerFor(port_.node);
        owner.macro != nullptr && owner.port != nullptr) {
        isMacroPort_ = true;
        macroId_ = owner.macro->id;
        portNodeUuid_ = owner.port->nodeUuid;
        deletePort_.setTooltip("Delete this macro port");
        deletePort_.setDestructive();
        deletePort_.onClick = [this] { deleteThePort(); };
        listLayer_.addAndMakeVisible(deletePort_); // after Disconnect all: the Tab order follows
    }
    addChildComponent(*searchPage_);
    searchPage_->onBackRequested = [this] { setSearchOpen(false); };
    searchPage_->onPick = [this](const PortTarget& target) { connectTarget(target); };
    searchPage_->onPreview = [this](const PortTarget* target) {
        if (controller_ != nullptr)
            controller_->setPreview(port_, target);
    };
    searchPage_->onHeightChanged = [this] { applyPages(); };
    for (const auto& connection : listPortConnections(editor_, port_)) {
        Entry entry;
        entry.row = std::make_unique<PortConnectionRow>(connection);
        entry.current = entry.to = (float)PortConnectionRow::heightFor(connection);
        wireRow(*entry.row);
        holder_->addAndMakeVisible(*entry.row);
        entries_.push_back(std::move(entry));
    }
    disconnectFade_.current = disconnectFade_.to = entries_.size() >= 2 ? 1.0f : 0.0f;
    layoutRows();
}

PortConnectionsPanel::~PortConnectionsPanel() {
    anim_.stop(updater_);
    pageAnim_.stop(pageUpdater_);
    stopTimer();
    if (controller_ != nullptr)
        controller_->panelClosed(this);
}

void PortConnectionsPanel::wireRow(PortConnectionRow& row) {
    row.onRemove = [this](PortConnectionRow& r) { removeConnection(r); };
    row.onNavigate = [this](PortConnectionRow& r, int step) { navigate(&r, step); };
    // A modulation connection: the knob sources panel's own controls and wiring, aimed at the knob the chain lands on.
    if (auto* mod = row.modRow())
        wireModSourceRow(*mod, editor_, row.connection().modCard, row.connection().modChannel, [this] { sync(); });
    row.onHighlight = [this](PortConnectionRow& r, bool on) {
        if (controller_ == nullptr)
            return;
        if (on)
            controller_->setHighlightedCable(r.cableId());
        else
            controller_->clearHighlightIf(r.cableId());
        if (on)
            scrollRowIntoView(r);
    };
}

// One undo step, with the cable retracting on the canvas (GraphEditor::disconnectCable).
void PortConnectionsPanel::removeConnection(PortConnectionRow& row) {
    const auto& group = row.connection().group;
    editor_.disconnectCable(row.connection().cable, std::vector<GraphEditor::VisibleCable>(group.begin(), group.end()));
    sync();
    focusEntry();
}

void PortConnectionsPanel::disconnectEverything() {
    if (controller_ != nullptr)
        controller_->disconnectAll(port_);
    sync();
    focusEntry();
}

// One undo step, the cables retracting; the node is gone after it, so the panel folds away.
void PortConnectionsPanel::deleteThePort() {
    if (!isMacroPort_)
        return;
    const juce::Component::SafePointer<PortConnectionsPanel> safe(this);
    editor_.getMacroController().deleteMacroPortManually(macroId_, portNodeUuid_);
    if (safe != nullptr)
        safe->dismiss();
}

juce::String PortConnectionsPanel::titleText() const {
    return ownTitle_ + " (" + connectionCountText(rowCount()) + ")";
}

int PortConnectionsPanel::rowCount() const {
    int n = 0;
    for (const auto& e : entries_)
        n += e.leaving ? 0 : 1;
    return n;
}

PortConnectionRow* PortConnectionsPanel::rowAt(int index) const {
    int n = 0;
    for (const auto& e : entries_)
        if (!e.leaving && n++ == index)
            return e.row.get();
    return nullptr;
}

PortConnectionRow* PortConnectionsPanel::rowFor(const GraphEditor::CableId& id) const {
    for (const auto& e : entries_)
        if (!e.leaving && e.row->cableId() == id)
            return e.row.get();
    return nullptr;
}

PortConnectionRow* PortConnectionsPanel::animatingRowFor(const GraphEditor::CableId& id) const {
    for (const auto& e : entries_)
        if (e.row->cableId() == id)
            return e.row.get();
    return nullptr;
}

int PortConnectionsPanel::slotHeightFor(const GraphEditor::CableId& id) const {
    for (const auto& e : entries_)
        if (e.row->cableId() == id)
            return juce::roundToInt(e.current);
    return 0;
}

float PortConnectionsPanel::outlineAlphaFor(const GraphEditor::CableId& id) const {
    for (const auto& e : entries_)
        if (e.row->cableId() == id)
            return e.outline;
    return 0.0f;
}

// True when `list` is exactly the rows that are not on their way out.
bool PortConnectionsPanel::followsSameConnections(const std::vector<PortConnection>& list) const {
    const auto isShown = [this](const PortConnection& c) {
        return std::any_of(entries_.begin(), entries_.end(),
                           [&c](const Entry& e) { return !e.leaving && e.row->cableId() == c.cable.id; });
    };
    const auto shown = std::count_if(entries_.begin(), entries_.end(), [](const Entry& e) { return !e.leaving; });
    return static_cast<size_t>(shown) == list.size() && std::all_of(list.begin(), list.end(), isShown);
}

void PortConnectionsPanel::sync() {
    if (editor_.getAudioEngine().getGraph().getNodeForId(port_.node) == nullptr) {
        dismiss();
        return;
    }
    if (searchOpen_ || picker_ != nullptr) {
        const auto now = juce::Time::getMillisecondCounter();
        if (now - lastRefreshMs_ >= 200) { // the graph can change under the page; a few reads a second are plenty
            lastRefreshMs_ = now;
            refreshTargets();
        }
    }
    const auto list = listPortConnections(editor_, port_);
    // The same cables as the motion in flight was started for: only names and colours follow, the motion plays on.
    if (motionActive_ && followsSameConnections(list)) {
        for (auto& e : entries_)
            if (!e.leaving)
                e.row->update(*std::find_if(list.begin(), list.end(),
                                            [&e](const PortConnection& c) { return c.cable.id == e.row->cableId(); }));
        return;
    }
    landMotion(); // a different change lands the one playing first
    for (auto& e : entries_) {
        const auto it = std::find_if(list.begin(), list.end(),
                                     [&e](const PortConnection& c) { return c.cable.id == e.row->cableId(); });
        e.leaving = it == list.end();
        if (!e.leaving)
            e.row->update(*it);
        else if (controller_ != nullptr)
            controller_->clearHighlightIf(e.row->cableId());
    }
    const PortConnectionRow* appeared = nullptr;
    for (size_t i = 0; i < list.size(); ++i) {
        const auto& connection = list[i];
        const bool known = std::any_of(entries_.begin(), entries_.end(), [&connection](const Entry& e) {
            return e.row->cableId() == connection.cable.id;
        });
        if (known)
            continue;
        Entry entry;
        entry.row = std::make_unique<PortConnectionRow>(connection);
        entry.restored = true; // a cable that appeared (an undo, a drag from the jack) grows in with the outline
        wireRow(*entry.row);
        holder_->addAndMakeVisible(*entry.row);
        appeared = entry.row.get();
        // In the canvas' own order: after the row of the closest cable before it that is shown.
        auto at = entries_.begin();
        for (size_t before = i; before-- > 0;) {
            const auto it = std::find_if(entries_.begin(), entries_.end(), [&list, before](const Entry& e) {
                return e.row->cableId() == list[before].cable.id;
            });
            if (it != entries_.end()) {
                at = it + 1;
                break;
            }
        }
        entries_.insert(at, std::move(entry));
    }
    disconnectFade_.to = list.size() >= 2 ? 1.0f : 0.0f;
    animateLayout();
    if (selectNewRow_ && appeared != nullptr) {
        selectNewRow_ = false;
        selectRow(appeared->cableId());
    }
    ensureFocusInside(); // a removed row must not leave the keyboard with nothing
}

// Marks the row a pick made, in view, so the eye finds what the press on the canvas did.
void PortConnectionsPanel::selectRow(const GraphEditor::CableId& id) {
    for (auto& e : entries_)
        e.row->setSelected(!e.leaving && e.row->cableId() == id);
    if (const auto* row = rowFor(id))
        scrollRowIntoView(*row);
}

void PortConnectionsPanel::dismiss() {
    stopTimer(); // a leaving panel must not go back for the keyboard
    stopPick();
    if (controller_ != nullptr) {
        controller_->clearHighlight();
        controller_->clearPreview();
    }
    if (onDismiss)
        onDismiss();
}

void PortConnectionsPanel::setMaxHeight(int height) {
    maxHeight_ = height;
    searchPage_->setMaxHeight(height);
    layoutRows();
}

// ---- layout ----

void PortConnectionsPanel::layoutRows() {
    int natural = 0;
    for (const auto& e : entries_)
        natural += juce::roundToInt(e.current);
    const int deleteHeight = isMacroPort_ ? kDeleteRowHeight : 0;
    const int room =
        maxHeight_ > 0
            ? juce::jmax(0, maxHeight_ - kTitleHeight - allCablesHeight() - kSplitRowHeight - deleteHeight - kBottomPad)
            : natural;
    const int viewHeight = juce::jmin(natural, room);
    const int rowWidth = natural > viewHeight ? kWidth - kScrollBar : kWidth;
    int y = 0;
    holder_->outlines.clear();
    for (auto& e : entries_) {
        y += exit_enter_slots::place(*e.row, e, y, rowWidth);
        if (e.outline > 0.0f)
            holder_->outlines.emplace_back(e.row->getBounds(), e.outline);
    }
    rowsTotal_ = y;
    holder_->setSize(rowWidth, rowsTotal_);
    holder_->repaint();
    desiredHeight_ = kTitleHeight + allCablesHeight() + viewHeight + kSplitRowHeight + deleteHeight + kBottomPad;
    listLayer_.setSize(kWidth, desiredHeight_);
    arrange();
    applyPages();
}

void PortConnectionsPanel::resized() { arrange(); }

int PortConnectionsPanel::allCablesHeight() const { return allCables_ != nullptr ? PortAllCablesRow::kHeight : 0; }

// A Macros card's output jack: the knob's own curve is the first row, ahead of each cable's own. The jack's index is
// the knob's (an output channel per macro).
void PortConnectionsPanel::addAllCablesRowIfMacroOutput() {
    if (port_.isInput || port_.isMidi)
        return;
    auto* node = editor_.getAudioEngine().getGraph().getNodeForId(port_.node);
    auto* macros = node != nullptr ? dynamic_cast<MacroControlModule*>(node->getProcessor()) : nullptr;
    if (macros == nullptr || port_.jack < 0 || port_.jack >= macros->getMacroCount())
        return;
    allCables_ = std::make_unique<PortAllCablesRow>(editor_, port_.node, port_.jack);
    listLayer_.addAndMakeVisible(*allCables_);
}

// The list page is laid out at its own height inside listLayer_, whatever height the panel has while the pages swap.
void PortConnectionsPanel::arrange() {
    const int deleteHeight = isMacroPort_ ? kDeleteRowHeight : 0;
    const int top = kTitleHeight + allCablesHeight();
    const int viewHeight = juce::jmax(0, desiredHeight_ - top - kSplitRowHeight - deleteHeight - kBottomPad);
    if (allCables_ != nullptr)
        allCables_->setBounds(0, kTitleHeight, kWidth, PortAllCablesRow::kHeight);
    viewport_.setBounds(0, top, kWidth, viewHeight);
    split_.setBounds(6, top + viewHeight + 3, kWidth - 12, SplitButton::kHeight);
    const int footerY = top + viewHeight + kSplitRowHeight;
    // The icon sits in the title row, centred vertically, its right edge on the remove column's (the rows' own edge).
    const int side = disconnectAll_.preferredWidth();
    disconnectAll_.setBounds(holder_->getWidth() - ModDotGlyphButton::kRowEdgeInset - side, (kTitleHeight - side) / 2,
                             side, side);
    disconnectAll_.setVisible(disconnectFade_.current > 0.0f);
    disconnectAll_.setAlpha(juce::jlimit(0.0f, 1.0f, disconnectFade_.current));
    disconnectAll_.setInterceptsMouseClicks(disconnectFade_.to > 0.0f, false);
    if (isMacroPort_) {
        const int dw = deletePort_.preferredWidth();
        deletePort_.setBounds((kWidth - dw) / 2, footerY + 4, dw, kDeleteRowHeight - 8);
    }
}

void PortConnectionsPanel::paint(juce::Graphics& g) {
    const auto p = modDotPaletteFor(*this);
    const float listAlpha = 1.0f - searchAmount_; // the title and rules belong to the list page, which fades out
    if (listAlpha <= 0.0f)
        return;
    g.setColour(p.text.withMultipliedAlpha(listAlpha));
    g.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
    // The title stops short of the "Disconnect all" icon at the right.
    g.drawText(titleText(),
               juce::Rectangle<int>(0, 0, getWidth(), kTitleHeight)
                   .reduced(12, 0)
                   .withTrimmedRight(ModDotLinkButton::kIconSide + ModDotGlyphButton::kRowEdgeInset),
               juce::Justification::centredLeft, true);
    const int deleteHeight = isMacroPort_ ? kDeleteRowHeight : 0;
    if (isMacroPort_) { // a rule above the destructive action
        g.setColour(p.border.withAlpha(listAlpha));
        g.fillRect(juce::Rectangle<int>(8, desiredHeight_ - kBottomPad - deleteHeight, kWidth - 16, 1));
    }
    if (rowsTotal_ > 0) { // a rule between the connections and the actions under them
        g.setColour(p.border.withAlpha(listAlpha));
        g.fillRect(
            juce::Rectangle<int>(8, desiredHeight_ - kBottomPad - deleteHeight - kSplitRowHeight, kWidth - 16, 1));
    }
}

// ---- keyboard ----

void PortConnectionsPanel::focusEntry() {
    if (searchOpen_) {
        searchPage_->focusEntry();
        return;
    }
    for (auto& e : entries_)
        if (!e.leaving) {
            e.row->removeButton().grabKeyboardFocus();
            return;
        }
    split_.leftHalf().grabKeyboardFocus(); // nothing to remove: adding one is the main action
}

// Up/Down walk the rows' remove buttons, then the Add destination | Pick on canvas buttons, then "Disconnect all" when
// it is showing, then "Delete port" on a macro's port.
void PortConnectionsPanel::navigate(juce::Component* from, int step) {
    struct Stop {
        juce::Component* control;
        juce::Component* container;
    };
    std::vector<Stop> stops;
    for (auto& e : entries_)
        if (!e.leaving)
            stops.push_back({&e.row->removeButton(), e.row.get()});
    stops.push_back({&split_.leftHalf(), &split_});
    if (disconnectFade_.to > 0.0f)
        stops.push_back({&disconnectAll_, &disconnectAll_});
    if (isMacroPort_)
        stops.push_back({&deletePort_, &deletePort_});
    if (stops.empty())
        return;
    int index = (int)stops.size() - 1;
    for (int i = 0; i < (int)stops.size(); ++i)
        if (from != nullptr && (stops[(size_t)i].container == from || stops[(size_t)i].container->isParentOf(from)))
            index = i;
    index = juce::jlimit(0, (int)stops.size() - 1, index + step);
    stops[(size_t)index].control->grabKeyboardFocus();
}

void PortConnectionsPanel::scrollRowIntoView(const PortConnectionRow& row) {
    const auto bounds = row.getBounds();
    const int top = viewport_.getViewPositionY();
    const int height = viewport_.getViewHeight();
    if (bounds.getY() < top)
        viewport_.setViewPosition(0, bounds.getY());
    else if (bounds.getBottom() > top + height)
        viewport_.setViewPosition(0, bounds.getBottom() - height);
}

bool PortConnectionsPanel::keyPressed(const juce::KeyPress& key) {
    if (picker_ != nullptr && picker_->handleChoiceKey(key))
        return true;
    if (key == juce::KeyPress::escapeKey) {
        if (isModCurvePopoverOpen()) // a row's curve box takes Esc first, wherever the keyboard focus is
            closeModCurvePopover();
        else if (picker_ != nullptr)
            stopPick();
        else if (searchOpen_)
            searchPage_->stepBack();
        else
            dismiss();
        return true;
    }
    if (searchOpen_)
        return false; // the search page walks its own rows
    if (key.getModifiers().isAltDown())
        return false; // Option+arrows step to the neighbouring control
    if (key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::downKey)) {
        navigate(juce::Component::getCurrentlyFocusedComponent(), key.isKeyCode(juce::KeyPress::upKey) ? -1 : 1);
        return true;
    }
    return false;
}

bool PortConnectionsPanel::focusIsInside() const {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    return focused != nullptr && (focused == this || isParentOf(focused));
}

void PortConnectionsPanel::ensureFocusInside() {
    auto* peer = getPeer();
    if (peer == nullptr || !isShowing() || focusIsInside())
        return;
    // A click on the canvas moves the keys to the app window while the panel fades out; pulling the panel's window to
    // the front now would re-show it mid-fade.
    if (auto* window = getTopLevelComponent(); window != nullptr && PopupMotion::isDismissing(*window))
        return;
    if (somethingOverPanelHoldsKeys(picker_.get()))
        return;
    if (!peer->isFocused()) {
        if (auto* window = getTopLevelComponent())
            window->toFront(true); // the panel's window must be the key one before a control can take the keys
        return;
    }
    focusEntry();
}

void PortConnectionsPanel::timerCallback() {
    ensureFocusInside();
    if (focusIsInside() || ++focusTries_ > 60)
        stopTimer();
}

// The panel's window only becomes the key window a moment after it is shown, so focus is taken as soon as it can give
// it.
void PortConnectionsPanel::parentHierarchyChanged() {
    if (getParentComponent() != nullptr && !focusIsInside())
        startTimerHz(30);
}

void PortConnectionsPanel::visibilityChanged() {
    if (isShowing() && !focusIsInside() && !isTimerRunning()) {
        focusTries_ = 0;
        startTimerHz(30);
    }
}

} // namespace synth::ui
