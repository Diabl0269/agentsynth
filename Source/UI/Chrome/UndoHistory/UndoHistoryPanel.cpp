// Concern: the Undo History panel: a title strip with a close button over the shared list rows, and the jump a pick
// makes. The rows come from UndoHistoryRows (newest on top); the list keeps its place across a refresh, so a step the
// user adds grows in at the top, a redo step a new edit drops fades out while its slot closes, and a row that turns
// dimmed or plain fades across (ModMatrixPicker::refreshRows). It never holds a pointer into the document: it reads
// the undo manager's history each time it refreshes.
#include "UI/Chrome/UndoHistory/UndoHistoryPanel.h"
#include "AppUndoManager.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Chrome/UndoHistory/UndoHistoryRows.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Layout/FocusRegionOutlineFade.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PanelEdge.h"

namespace synth::ui {

namespace {

ModMatrixPicker::Item itemFor(const undo_history::Row& row) {
    ModMatrixPicker::Item item;
    item.id = row.id;
    item.text = row.text;
    item.detail = row.detail;
    item.dimmed = row.undone;
    item.ticked = row.current;
    item.keepsOpen = true;
    const auto spoken = row.detail.isNotEmpty() ? row.text + ", " + row.detail : row.text;
    item.accessibleName = spoken + (row.undone ? ", undone" : row.current ? ", current step" : juce::String());
    return item;
}

int currentRowId(const AppUndoManager::History& history) {
    return history.done.empty() ? undo_history::kStartId : history.done.back().id;
}

} // namespace

UndoHistoryPanel::UndoHistoryPanel(AppUndoManager& undo)
    : undo_(undo)
    , close_("Hide Undo History", synth::theme::Glyph::Close, IconButton::Style::Round) {
    setComponentID("undoHistoryPanel");
    setTitle("Undo History");
    setWantsKeyboardFocus(true); // a focus-region root takes the keys itself and hands them to its list
    outline_ = std::make_unique<FocusRegionOutlineFade>(*this);

    title_.setText("Undo History", juce::dontSendNotification);
    title_.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    title_.setInterceptsMouseClicks(false, false);
    title_.setAccessible(false); // the panel's own title says it
    addAndMakeVisible(title_);
    lookAndFeelChanged();

    close_.setComponentID("undoHistoryClose");
    close_.setTitle("Hide Undo History");
    close_.onClick = [this] {
        if (onCloseRequested)
            onCloseRequested();
    };
    addAndMakeVisible(close_);
    setShortcutText({});

    list_ = std::make_unique<ModMatrixPicker>("step", std::vector<ModMatrixPicker::Item>{}, 0,
                                              [this](int id) { jumpTo(id); });
    list_->setComponentID("undoHistoryList");
    list_->setPaintsFocusOutline(false); // the panel draws the one focus ring
    list_->setFlat(true);                // and is the only box around the list
    list_->setAccessibleNames("Undo History steps", "Search undo steps");
    list_->setSearchPlaceholder("Search steps");
    list_->onDismissRequested = [this] {
        if (onCloseRequested)
            onCloseRequested();
    };
    list_->setRowSource([this](const juce::String& query) {
        ModMatrixPicker::QueryRows rows;
        const auto words = searchQueryWords(query);
        for (const auto& row : undo_history::rowsFor(undo_.getHistory()))
            if (words.isEmpty() || searchWordsMatch(row.text + " " + row.detail, words))
                rows.items.push_back(itemFor(row));
        rows.highlight = query;
        return rows;
    });
    addAndMakeVisible(*list_);

    synth::testmode::setStateProvider(*this, [this](juce::DynamicObject& into) {
        juce::StringArray rows, dimmed;
        int current = -1;
        const auto all = undo_history::rowsFor(undo_.getHistory());
        for (size_t i = 0; i < all.size(); ++i) {
            rows.add(all[i].text);
            if (all[i].undone)
                dimmed.add(all[i].text);
            if (all[i].current)
                current = (int)i;
        }
        into.setProperty("rows", rows.joinIntoString("|"));
        into.setProperty("dimmedRows", rows.isEmpty() ? juce::String() : dimmed.joinIntoString("|"));
        into.setProperty("dimmedCount", dimmed.size());
        into.setProperty("currentRow", current);
        into.setProperty("rowCount", (int)all.size());
        into.setProperty("open", wantsOpen_);
    });
}

// The keys leave first: a focused search field going away hands focus up to this root, whose focusGained would reach
// back into the half-destroyed list.
UndoHistoryPanel::~UndoHistoryPanel() {
    setWantsKeyboardFocus(false);
    list_.reset();
}

void UndoHistoryPanel::setShortcutText(const juce::String& key) {
    close_.setTooltip(key.isNotEmpty() ? "Hide Undo History (" + key + ")" : juce::String("Hide Undo History"));
}

void UndoHistoryPanel::refresh() {
    if (refreshing_)
        return;
    const juce::ScopedValueSetter<bool> guard(refreshing_, true);
    list_->refreshRows(currentRowId(undo_.getHistory()));
}

void UndoHistoryPanel::focusList() { list_->focusSearch(); }

// One pass, however far the row is: AppUndoManager::jumpBy restores every step between in a single bracket, so the
// canvas glides once and the document turns dirty once. The list then refreshes in place: the tick moves to the
// picked row and the rows it passed fade between dimmed and plain.
void UndoHistoryPanel::jumpTo(int rowId) {
    const int steps = undo_history::stepsTo(undo_.getHistory(), rowId);
    if (steps != 0 && undo_.jumpBy(steps) != 0 && onJumped)
        onJumped();
    refresh();
}

void UndoHistoryPanel::chooseRowForTest(int visibleIndex) { list_->chooseVisibleItemForTest(visibleIndex); }
bool UndoHistoryPanel::sendKeyForTest(const juce::KeyPress& key) { return list_->sendKeyForTest(key); }
int UndoHistoryPanel::getHighlightedRowForTest() const { return list_->getHighlightedItemIndexForTest(); }
std::vector<juce::String> UndoHistoryPanel::getRowTextsForTest() const { return list_->getVisibleItemTextsForTest(); }
bool UndoHistoryPanel::isRowTickedForTest(int visibleIndex) const {
    return list_->isVisibleItemTickedForTest(visibleIndex);
}
float UndoHistoryPanel::getRowDimAmountForTest(int visibleIndex) const {
    return list_->getVisibleItemDimAmountForTest(visibleIndex).value_or(-1.0f);
}

void UndoHistoryPanel::resized() {
    // The content keeps its full width while the panel slides, so opening reveals it instead of re-flowing it.
    auto bounds = juce::Rectangle<int>(0, 0, juce::jmax(getWidth(), kWidth), getHeight());
    auto header = bounds.removeFromTop(kHeaderHeight).reduced(10, 0);
    close_.setBounds(header.removeFromRight(26).withSizeKeepingCentre(26, 26));
    header.removeFromRight(synth::theme::themeOf(*this).metrics.captionGap); // the design system's one gap
    title_.setBounds(header);
    list_->setBounds(bounds.reduced(6, 0).withTrimmedBottom(6));
}

void UndoHistoryPanel::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.fillAll(theme.colors.bg0);
    g.setColour(synth::theme::panelEdgeColour(theme.colors));
    g.fillRect(0, 0, 1, getHeight()); // the edge it shares with the canvas
    g.fillRect(0, 0, getWidth(), 1);  // and the toolbar
}

// The accent outline every focus-region root draws while the keys are inside it, easing out when they leave.
void UndoHistoryPanel::paintOverChildren(juce::Graphics& g) { outline_->paint(g); }

// Tab or a direct-focus key lands on the root; the keys belong in the list's search field, where Up, Down, Return and
// Escape act.
void UndoHistoryPanel::focusGained(FocusChangeType) {
    if (hasKeyboardFocus(false) && list_ != nullptr && list_->isShowing())
        focusList();
}

void UndoHistoryPanel::lookAndFeelChanged() {
    title_.setColour(juce::Label::textColourId, synth::theme::themeOf(*this).colors.textPrimary);
}

} // namespace synth::ui
