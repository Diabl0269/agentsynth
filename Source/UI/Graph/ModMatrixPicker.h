#pragma once

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/PopoverContent.h"
#include "UI/Layout/SearchMatch.h"
#include "UI/Theme/IconLibrary.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {
class SearchPillField;
enum class ModuleCategory; // UI/Graph/CableColour.h

/** The Mod Matrix's source/destination picker: a search field over a list grouped under category
 *  headers. Lives in a juce::CallOutBox the caller launches (see ModMatrixComponent); it never
 *  launches one itself. Choosing a row reports its id through `onChoose` and closes the box, so the
 *  caller applies it exactly as it would a combo selection.
 *
 *  Typing filters case-insensitively by the row text (module title plus output or target label) and its
 *  `searchText`, word by word: each space-separated word must appear somewhere in them (synth::ui::searchMatches), and
 *  highlights the matched letters in the row text and its detail line; a
 *  category header shows only while one of its rows does. A row the filter takes out fades while its slot closes up;
 *  the highlight and a pick only ever land on rows that are still shown. Only the rows in view (plus a few) exist as
 *  components, so a list of thousands opens and filters at once. The
 *  highlighted row on a query is the best match (synth::ui::searchScore), the first among equals. The popup's height is
 * fixed by the full list, so it never resizes under the cursor while filtering. Up/Down move the highlight, Return
 *  picks it (the first match until moved), Escape closes; Tab steps onto a row's action button, if it has one.
 *  It can also sit in a caller's own panel (the command palette), which then closes it through onDismissRequested.
 *
 *  Styling is self-contained (opaque themed panel, explicit colours), like MidiDestinationPicker: a
 *  parentless CallOutBox is a new top-level window that does not inherit the app's LookAndFeel. */
class ModMatrixPicker
    : public juce::Component
    , public AppUndoAware
    , public PopoverContent {
public:
    /** A small icon button at a row's right end ("Show plugin window"). `title` is what a screen reader says. */
    struct RowAction {
        juce::String title;
        juce::String tooltip;
        synth::theme::Icon icon = synth::theme::Icon::ActionDetachWindow;
    };

    struct Item {
        int id = 0;
        juce::String category; // header this row sits under; empty = no header (a flat list)
        juce::String text;     // what the row shows and what the search matches
        // Extra words the search also matches but the row does not show (the add-automation picker puts the
        // module title here, since its rows read as just the parameter name under a module header).
        juce::String searchText;
        // A muted second line under the text, also searched (the add-modulator picker says where an LFO lives
        // and what it moves). Empty = a one-line row.
        juce::String detail;
        // False = shown greyed, never highlighted or picked; `detail` should say why.
        bool enabled = true;
        // The row the list is about right now (the current source): a tick before the text.
        bool ticked = false;
        // Drawn in the muted colour but still picked like any row (an undone step of the Undo History); a change of it
        // while the list stays open fades.
        bool dimmed = false;
        // A row that creates something ("New LFO"): a green plus before the text and a "New" tag at the right. It
        // stays in the list whatever the search says, so a query that finds nothing can still create.
        bool isNew = false;
        // With isNew: the row shows only while the query is not empty and matches its `searchText` (not its text), so
        // "Create new LFO" appears for "lfo" and never for the empty query.
        bool createsOnMatch = false;
        // A muted word at the row's right end naming what the row is ("Track", "Module"); searched like the text and
        // announced after it. A `isNew` row shows its "New" tag instead.
        juce::String tag;
        // What a screen reader announces for the row when it should say more than `text` (the add-automation picker
        // adds where the module lives). Empty = `text` (and `detail`).
        juce::String accessibleName;
        // A muted note at the right, before the tag, that the search does not read (an action's key).
        juce::String hint;
        // Set = an on/off row showing this state: a pick flips it in place and the list stays open.
        std::optional<bool> switchOn;
        // Set = the row has an icon button at its right end; pressing it reports the id through onRowAction.
        std::optional<RowAction> action;
        // A pick reports the id and the list stays open: the caller swaps the rows (reloadRows) or closes it.
        bool keepsOpen = false;
        // The heading row of a list one level down: a back chevron and bold text. It is pickable (the way back) but the
        // highlight never starts on it.
        bool backRow = false;
        // A module-family icon before the text, in that family's cable colour.
        std::optional<ModuleCategory> familyIcon;
        // The text in the warning colour: a choice that is set but gone.
        bool warning = false;
    };

    /** The rows one query shows, for a caller that finds and orders them itself (setRowSource). */
    struct QueryRows {
        std::vector<Item> items;
        juce::String highlight; // the words whose matched letters are drawn bold
    };

    ModMatrixPicker(juce::String what, std::vector<Item> items, int selectedId, std::function<void(int)> onChoose);
    ~ModMatrixPicker() override;

    /** Runs once from the destructor, however the picker closed (a pick, Escape, a click away): the launcher's cue
     *  to hand keyboard focus back. After a pick it runs after `onChoose`. */
    std::function<void()> onClosed;
    /** A row's action button was pressed (by click, or Tab then Return); the picker closes first, as on a pick. */
    std::function<void(int)> onRowAction;
    /** How a picker that is not inside a CallOutBox closes (Escape, a pick); a CallOutBox closes itself. */
    std::function<void()> onDismissRequested;
    /** A row's own menu was asked for: a right-click on it (`anchor` empty: open at the pointer) or Shift+F10 on the
     *  highlighted row (`anchor` is the row's area on screen). The list stays open; a right-click never picks. */
    std::function<void(int id, const std::optional<juce::Rectangle<int>>& anchor)> onRowMenu;
    /** F2 on the highlighted row; the list stays open. */
    std::function<void(int id)> onRowRename;

    /** Puts a text field over row `id`, holding `text` selected: Return hands the typed text to `onCommit` and removes
     *  the field, Escape or leaving it removes it. False when no listed row has that id. */
    bool beginRowEdit(int id, const juce::String& text, std::function<void(const juce::String&)> onCommit);
    bool isRowEditOpen() const noexcept { return rowEditor_ != nullptr; }

    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void lookAndFeelChanged() override;
    void parentHierarchyChanged() override;
    // Repaints the focus outline: a call-out is its own window, so nothing else will when focus moves.
    void focusOfChildComponentChanged(FocusChangeType) override { repaint(); }
    /** Off for a picker inside a panel that draws the focus outline itself, so focus shows one ring, not two. */
    void setPaintsFocusOutline(bool paints) noexcept { paintsFocusOutline_ = paints; }
    /** For a picker docked in a panel: no card of its own, the search field at the top over a divider. */
    void setFlat(bool flat);

    /** Re-words what a screen reader announces for the box and its search field, for a caller that reuses the
     *  picker for something other than modulation. The search field's placeholder follows `what`. */
    void setAccessibleNames(const juce::String& pickerTitle, const juce::String& searchTitle);
    /** The search field's placeholder, for a picker that also creates ("Search or create a source"); the default is
     *  "Search <what>s...". */
    void setSearchPlaceholder(const juce::String& text);
    /** The key cap in the empty search field: the key that opens this picker ("" for none). */
    void setSearchShortcutHint(const juce::String& key);

    /** From now on each edit asks `rowsFor` for the whole list and shows every row it returns, in order, with the
     *  first pickable one highlighted; the picker's own filter is off. Runs it once at once. */
    void setRowSource(std::function<QueryRows(const juce::String& query)> rowsFor);

    /** For a row-source picker: puts `query` in the search field and shows the rows the source gives for it, the new
     *  list fading in as a whole (a level swap). The highlight starts on the first pickable row after any back row. */
    /** `slideFromX` is where the new rows start, in px right (+) or left (-) of their place, and slide in from while
     * they fade in (a level entered slides in from the right, one left from the left); 0 is a fade only. */
    void reloadRows(const juce::String& query, int slideFromX = 0);
    /** For a row-source picker whose rows changed under the user (a choice was picked): clears the search field and
     *  rebuilds the list in place, with no list fade. The view stays where it was, the highlight goes to row
     *  `highlightId`, and a tick that moved fades across. */
    void refreshRows(int highlightId);
    /** What the search field holds now. */
    juce::String getSearchText() const;
    /** Keyboard focus to the search field, where Up, Down and Return act (a picker hosted in a panel). */
    void focusSearch();

    /** Replaces the rows (the list can fill after a download); the new rows fade in and the search text stays. */
    void setItems(std::vector<Item> items);
    /** Puts `footer` in a strip `height` tall under the list and grows the popup to fit; replaces an earlier one. */
    void setFooter(std::unique_ptr<juce::Component> footer, int height);
    /** Removes the footer and shrinks the popup back. */
    void clearFooter();
    juce::Component* getFooter() const noexcept { return footer_.get(); }

    /** Closes the launching CallOutBox, if any. Called on a pick and on Escape. */
    void dismiss();

    /** Its rows were listed when it opened and an undo can remove what they name: it closes without picking. */
    void appUndoneOrRedone() override { dismiss(); }

    bool growsFromOpener() const override { return true; }

    // ---- Test seams ----
    void setSearchTextForTest(const juce::String& text);
    juce::String getSearchTextForTest() const;
    /** Visible rows in order: category headers (while showing) and item texts. */
    std::vector<juce::String> getVisibleRowNamesForTest() const;
    /** Just the visible item texts, the rows a pick can land on. */
    std::vector<juce::String> getVisibleItemTextsForTest() const;
    /** The second lines of the visible item rows, in order (empty for a one-line row). */
    std::vector<juce::String> getVisibleItemDetailsForTest() const;
    /** The highlighted letter ranges of the visible item rows' text, in order (empty for a row with no hit). */
    std::vector<std::vector<SearchSpan>> getVisibleItemHighlightSpansForTest() const;
    /** False for a visible item row shown disabled. */
    bool isVisibleItemPickableForTest(int index) const;
    /** True for a visible item row drawn with the current-item tick / the plus and "New" tag. */
    bool isVisibleItemTickedForTest(int index) const;
    bool isVisibleItemNewForTest(int index) const;
    juce::String getSearchPlaceholderForTest() const;
    /** Picks the nth visible ITEM row, as a click on it would. */
    void chooseVisibleItemForTest(int index);
    /** Sends a key to the search field, as typing would. */
    bool sendKeyForTest(const juce::KeyPress& key);
    int getHighlightedItemIndexForTest() const noexcept { return highlighted_; }
    /** Whether Tab moved the highlight onto the highlighted row's action button. */
    bool isActionSelectedForTest() const noexcept { return actionSelected_; }
    /** The on/off state of the nth visible item row (nothing for a plain row). */
    std::optional<bool> getVisibleItemSwitchForTest(int index) const;
    /** The row's switch as eased right now (0 off .. 1 on); empty for a row with no switch or none on screen. */
    std::optional<float> getVisibleItemSwitchAmountForTest(int index) const;
    /** The row's tick as eased right now (0 none .. 1 shown); empty for a row with no component. */
    std::optional<float> getVisibleItemTickAmountForTest(int index) const;
    /** The row's dimming as eased right now (0 plain .. 1 muted); empty for a row with no component. */
    std::optional<float> getVisibleItemDimAmountForTest(int index) const;
    /** The nth visible item's action button component, while its row has one in view (else null). */
    juce::Component* getVisibleItemActionButtonForTest(int index) const;
    int getHeightForTest() const noexcept { return getHeight(); }
    /** The inline rename field while one is open (else null), and the commit or cancel its keys end with. */
    juce::TextEditor* getRowEditorForTest() noexcept { return rowEditor_.get(); }
    void finishRowEditForTest(bool commit) { finishRowEdit(commit); }
    /** Asks for the nth visible item's menu as a right-click on it would. */
    void rightClickVisibleItemForTest(int index);
    juce::TextEditor& getSearchEditorForTest() noexcept;
    /** The column the rows live in, and whether any row is still fading in or out of the filter. */
    juce::Component& getRowColumnForTest() noexcept { return rowColumn_; }
    float getListSlideForTest() const { return viewport_.getTransform().getTranslationX(); }
    bool isFilterFadingForTest() const;
    /** How many row components exist: the rows in view plus a few, however long the list. */
    int getRowComponentCountForTest() const noexcept { return (int)pool_.size(); }
    /** How many row components the filter passes have steered: the on-screen ones, never the whole list. */
    int getRowsSteeredForTest() const noexcept { return rowsSteered_; }
    /** The viewport's top edge, and whether the highlighted row is inside the view. */
    int getViewTopForTest() const noexcept { return viewport_.getViewPositionY(); }
    bool isHighlightInViewForTest() const;
    /** Whether the list's first line (its first header, else its first row) is a component fully inside the view. */
    bool isFirstEntryInViewForTest() const;

private:
    class Row;

    /** One line of the list, header or item, whether or not it has a row component right now. */
    struct Entry {
        bool header = false;
        int item = 0; // into items_; for a header, the first item under it
        int height = 0;
        juce::String haystack; // what the search reads (items only)
        bool shown = true;     // what the filter says, at once; the row's fade follows
        bool wasShown = true;
        int y = 0;
        Row* row = nullptr; // the component showing it, while it is in view or fading
    };
    struct RowViewport : juce::Viewport {
        std::function<void()> onViewMoved;
        void visibleAreaChanged(const juce::Rectangle<int>&) override {
            if (onViewMoved)
                onViewMoved();
        }
    };

    void rebuildRows();
    void applyFilter();
    void keepLeavingRows(const std::vector<Item>& before);
    void steerRows();
    void layoutEntries();
    void syncRows();
    Row& acquireRow(int entryIndex);
    void releaseRow(Entry& entry);
    void onRowFadeFrame();
    void applyListSlide();
    bool anyRowFading() const;
    void moveHighlight(int delta);
    int nextPickable(int from, int step) const;
    void setHighlight(int visibleItemIndex);
    void hoverEntry(int entryIndex);
    void chooseEntry(int entryIndex);
    void chooseHighlighted();
    void pressAction(int entryIndex);
    // ModMatrixPickerCreate.cpp: a row's menu and inline rename.
    void requestRowMenu(int entryIndex, const std::optional<juce::Rectangle<int>>& anchor);
    bool handleRowKey(const juce::KeyPress& key);
    void finishRowEdit(bool commit);
    bool selectAction(bool on);
    void buildEntries();
    void applySourceRows();
    const juce::String& displayQuery() const noexcept { return rowSource_ ? sourceHighlight_ : query_; }
    void applyColours();
    int preferredHeight() const;
    const Item& itemAtVisible(int visibleIndex) const;

    juce::String what_;
    juce::String placeholder_;
    std::vector<Item> items_;
    int selectedId_ = 0;
    std::function<void(int)> onChoose_;

    std::unique_ptr<SearchPillField> searchEditor_;
    RowViewport viewport_;
    juce::Component rowColumn_;
    FadeVisibility listFade_{&rowColumn_};
    int listSlideX_ = 0; // where the fading-in list started, px from its place (see reloadRows)
    std::unique_ptr<juce::TextEditor> rowEditor_; // the inline rename field, over a row of rowColumn_
    std::unique_ptr<FadeVisibility> rowEditFade_;
    std::function<void(const juce::String&)> rowEditCommit_;
    std::unique_ptr<juce::Component> footer_;
    int footerHeight_ = 0;
    std::vector<std::unique_ptr<Row>> pool_; // bound and free row components; each owns its fade
    std::vector<Row*> freeRows_;
    std::vector<Entry> entries_;
    std::vector<int> visibleItems_; // entries_ indices of the items the filter keeps, in order
    juce::String query_;
    int highlighted_ = 0; // index into visibleItems_
    bool laidOut_ = false;
    bool markGutter_ = false; // some row carries a tick or a new mark, so every row leaves room for one
    bool syncing_ = false;
    bool actionSelected_ = false; // Tab put the highlight on the highlighted row's action button
    int rowsSteered_ = 0;
    std::function<QueryRows(const juce::String&)> rowSource_;
    juce::String sourceHighlight_;
    bool paintsFocusOutline_ = true;
    bool flat_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModMatrixPicker)
};

} // namespace synth::ui
