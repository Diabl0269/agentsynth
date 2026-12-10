#pragma once

#include "Modules/Shapes/ShapeLibrary.h"
#include "SoundBrowser/LoopStretch.h"
#include "SoundBrowser/SoundFolderBook.h"
#include "SoundBrowser/SoundIndex.h"
#include "SoundBrowser/SoundLists.h"
#include "SoundBrowser/SoundPreviewPlayer.h"
#include "SoundPacks/SoundPackInstaller.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Layout/NonModalLabel.h"
#include "UI/Layout/ScrollTween.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Library/SoundBrowser/SoundDetailFields.h"
#include "UI/Library/SoundBrowser/SoundFilterChipRow.h"
#include "UI/Library/SoundBrowser/SoundFilterModel.h"
#include "UI/Library/SoundBrowser/SoundFilterPanel.h"
#include "UI/Library/SoundBrowser/SoundFiltersButton.h"
#include "UI/Library/SoundBrowser/SoundPreviewFooter.h"
#include <algorithm>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

class ShortcutManager;

namespace synth::ui {
class SearchPillField;

class ChevronTurn;

/** The Sounds view of the left sidebar: Places, folders, search results and a footer for the selected sound. The rows
 *  are painted and one accessibility list speaks the selected one, the same pattern as the module library. */
class SoundBrowserComponent
    : public juce::Component
    , public juce::DragAndDropContainer
    , public juce::FileDragAndDropTarget
    , public juce::SettableTooltipClient
    , public KeyboardContextMenuProvider
    , public synth::testmode::StateSource
    , private juce::ScrollBar::Listener
    , private synth::soundpacks::SoundPackInstaller::Listener
    , private synth::soundbrowser::SoundFolderBook::Listener
    , private juce::FocusChangeListener
    , private juce::ChangeListener
    , private juce::KeyListener
    , private synth::shapes::ShapeLibrary::Listener
    , private synth::soundbrowser::SoundIndex::Listener {
public:
    static constexpr int kSearchHeight = 34;
    static constexpr int kPathHeight = 26;
    static constexpr int kRowHeight = 30;
    static constexpr int kFooterInfoHeight = 44; // the sound's name and place
    static constexpr int kFooterHeight = kFooterInfoHeight + SoundPreviewFooter::kHeight;
    static constexpr int kCompactFooterHeight = SoundPreviewFooter::kCompactHeight;
    static constexpr int kMinListRows = 2; // the list keeps this many rows before the footer or the panel give way
    static constexpr int kFiltersButtonWidth = 84;
    static constexpr int kDragStartThresholdPx = 4; // how far a pressed Sound row moves before it becomes a drag

    static constexpr const char* kFavouritesId = "@favourites";
    static constexpr const char* kRecentId = "@recent";
    static constexpr const char* kShapesId = "@shapes";

    /** GetPack is a pack you have not downloaded (greyed, with its size); AddFolder is the "Add folder..." row; Shape
     * is a saved or built-in curve under the Shapes place; PackHeading is the "Get more" row that folds the GetPack
     * rows away (its soundCount is how many packs it holds). */
    enum class RowKind { Hint, Place, Folder, Sound, GetPack, AddFolder, Shape, PackHeading };

    struct Row {
        RowKind kind = RowKind::Hint;
        juce::String text;            ///< Name shown (and matched by the search).
        juce::String detail;          ///< Right column.
        juce::String placeId, folder; ///< Where a Place or Folder row leads.
        int soundCount = 0;
        std::optional<synth::soundbrowser::SoundEntry> entry; ///< Sound rows only.
        juce::String packId;                                  ///< GetPack rows: the hosted pack.
        juce::int64 bytes = 0;                                ///< GetPack rows: the download size.
        float progress = -1.0f;                               ///< GetPack rows while busy: 0 to 1, negative = unknown.
        bool busy = false;                                    ///< GetPack rows: downloading, checking or installing.
        bool cancellable = false;                             ///< GetPack rows: the download can still be stopped.
        bool viaInstrument = false;                           ///< GetPack rows in search: matched an instrument name.
        bool userFolder = false;                              ///< Place rows: one of the user's own folders.
        bool missing = false;                                 ///< Place rows: the folder is not there now.
        bool scanning = false;                                ///< Place rows: its sounds are still being found.
        std::optional<synth::shapes::LibraryShape> shape;     ///< Shape rows only.
        bool navigable() const { return kind != RowKind::Hint; }
    };

    /** The name a row shows: sound, folder, place and pack names get `displayName`; row.text stays the raw name. */
    static juce::String shownName(const Row& row);

    struct PathPart {
        juce::String label, placeId, folder;
        juce::Rectangle<int> bounds;
    };

    SoundBrowserComponent(synth::soundbrowser::SoundIndex& index, synth::soundbrowser::SoundLists& lists);
    ~SoundBrowserComponent() override;

    /** Lists the packs the installer offers but this device lacks ("Get more") and starts their downloads. Null (the
     *  default) lists none. The installer must outlive the view. */
    void setPackInstaller(synth::soundpacks::SoundPackInstaller* installer);
    /** Shows "Add folder..." and the folder menu, and edits the user's folders through `book`. Null shows neither. */
    void setFolderBook(synth::soundbrowser::SoundFolderBook* book);

    /** Which details a sound's row, spoken text and footer list. A change cross-fades the old details into the new
     *  (`animate` false, or the view not on screen, swaps them at once). */
    void setDetailFields(const SoundDetailFields& fields, bool animate = true);
    const SoundDetailFields& getDetailFields() const { return detailFields_; }
    /** 1 at rest; less while the details cross-fade. */
    float getDetailFadeForTest() const { return detailFade_; }
    void completeDetailFadeForTest() { detailAnim_.completeForTest(); }
    /** What the row at `index` shows at the view's width, and the footer's second line for it. */
    juce::String shownDetailText(int rowIndex) const;
    juce::String footerLineForTest(int rowIndex) const;
    juce::String spokenRowForTest() const;

    /** A sound row became the selection (arrow, click). */
    std::function<void(const synth::soundbrowser::SoundEntry&)> onSoundSelected;
    /** Return or a double-click on a sound row. */
    std::function<void(const synth::soundbrowser::SoundEntry&)> onSoundActivated;

    // ---- Filters (SoundBrowserFilters.cpp) ----------------------------------------------------------------
    synth::ui::SoundFilterModel& getFilters() { return filters_; }
    bool areFiltersOpen() const { return filtersOpen_; }
    /** Opens or closes the Filters panel under the search; it pushes the list down and grows 190 ms. */
    void setFiltersOpen(bool open, bool animate = true);
    /** The filters changed from outside the panel (a test, a restore): chips, panel and list follow. */
    void applyFiltersChanged();
    /** The song's key when the project has one; "" otherwise. Adds the Song key chip to the Key group. */
    void setSongKey(const juce::String& key);
    /** The song's tempo for the Near song tempo filter; when unset it reads 120. */
    std::function<double()> songTempoProvider;
    /** Where the list starts now: below the search, the chips, the open panel and the path bar. */
    int getListTop() const { return listTop_; }
    SoundFiltersButton& getFiltersButton() { return filtersButton_; }
    SoundFilterPanel& getFilterPanel() { return filterPanel_; }
    /** The viewport the panel scrolls in when the column is too short to show all of it. */
    juce::Viewport& getPanelViewport() { return panelHost_; }
    SoundFilterChipRow& getChipRow() { return chipRow_; }
    bool isFilterMotionRunning() const { return panelAnim_.isRunning() || chipRow_.isMotionRunning(); }
    void completeFilterMotionForTest();
    void setAnimateOffscreenForTest(bool on);

    // ---- Preview (SoundBrowserPreview.cpp) ------------------------------------------------------------------
    /** The audio engine's preview player (may be null: the view then plays nothing). Applies the preview volume. */
    void setPreviewPlayer(synth::soundbrowser::SoundPreviewPlayer* player);
    /** Auto-play, the preview volume and Match key as persisted; does not call onPreviewSettingsChanged. */
    void setPreviewSettings(bool autoPlay, float gainDb, bool matchKey = false);
    bool isAutoPlay() const { return footer_.isAutoPlay(); }
    bool isMatchKey() const { return footer_.isMatchKey(); }
    /** How a loop is fitted to the song now: its tempo to the transport's, and its key to the song's with Match key on.
     */
    synth::soundbrowser::LoopTarget loopTargetFor(const synth::soundbrowser::SoundEntry& entry) const;
    /** Test mode: `selectedName`, `selectedDetail` (the row's right-hand text) and `footerLine` (the footer's second
     *  line) of the selected sound, empty when none is; the sound menu's fields (docs/development/test-mode.md). */
    void addTestModeState(juce::DynamicObject& into) const override;
    float getPreviewGainDb() const { return footer_.getGainDb(); }
    /** Auto-play, Match key or the preview volume was changed by the user. */
    std::function<void()> onPreviewSettingsChanged;
    /** Plays the selected sound (a loop on the next bar when the song plays); false when none can play. */
    bool playSelected();
    void stopPreview();
    /** Shift+Space (the rebindable `soundPreviewToggle`): stops the preview when one sounds, else plays the selected
     *  sound. Plain Space is the song's play key and never reaches this. */
    bool togglePreview();
    /** The preview key pressed while the browser is off screen: toggles as above and returns what happened in words
     *  for a toast ("Previewing Kick", "Preview stopped", "No sound selected"). */
    juce::String togglePreviewReportingState();
    /** The user's bindings, read for the preview key (null: the factory key); the Play/Stop tooltip follows a rebind.
     *  Detach with null before the manager goes. */
    void setShortcutManager(ShortcutManager* manager);
    SoundPreviewFooter& getPreviewFooter() { return footer_; }
    /** What the footer shows at this height: the whole strip, the one-row strip, or nothing. */
    enum class FooterMode { Full, Compact, Hidden };
    FooterMode getFooterMode() const { return footerMode_; }

    // ---- Dragging a sound (SoundBrowserDrag.cpp) ----------------------------------------------------------------
    /** Starts dragging the Sound row `index` as the drag-and-drop payload `sound:<path>`; false for any other row. */
    bool beginSoundDrag(int index);
    bool isSoundDragging() const { return soundDragging_; }

    // ---- Shapes (SoundBrowserShapes.cpp) ------------------------------------------------------------------------
    /** Lists the library's shapes under a Shapes place and follows its changes. Null (the default) lists none. The
     *  library must outlive the view. */
    void setShapeLibrary(synth::shapes::ShapeLibrary* library);
    /** Starts dragging the Shape row `index` as the payload `shape:<kind>:<origin>:<name>`; false for any other row. */
    bool beginShapeDrag(int index);
    enum class ShapeAction { Rename, ShowInFinder, Delete };
    /** The right-click menu of a saved shape's row: Rename, Show in Finder (File Explorer on Windows), Delete. Built-in
     *  shapes and every other row get an empty menu. */
    juce::PopupMenu buildShapeMenu(int rowIndex) const;
    /** Opens that menu at the pointer (`anchor` empty) or at `anchor`, a screen area. */
    void showShapeMenu(int rowIndex, std::optional<juce::Rectangle<int>> anchor);
    /** Does what a menu item does to the saved shape shown at `rowIndex`; false for any other row. Delete asks first.
     */
    bool applyShapeAction(int rowIndex, ShapeAction action);
    /** Return on a Shape row: asks `onShapeActivated` to stamp it and notes it as used when it did; false when it did
     *  not. */
    bool activateSelectedShape();
    /** Delete or Backspace on a saved shape: asks, then deletes it; false for any other row. */
    bool deleteSelectedShape();
    /** Stamps the shape onto the selected card for Return; true when it landed (set by the app window). */
    std::function<bool(const synth::shapes::LibraryShape&)> onShapeActivated;
    /** The footer's text for a shape ("Filter shape, yours"), from the selected row; empty for any other row. */
    juce::String getShapeFooterText() const;

    // ---- Packs you do not have (SoundBrowserPacks.cpp) ----------------------------------------------------------
    /** Starts the shared installer's download of GetPack row `index`, or cancels it while it runs; false for any other
     *  row or when the installer refuses. */
    bool toggleDownload(int index);
    /** Where GetPack row `index`'s Download (Cancel) button is painted, in this view's coordinates. */
    juce::Rectangle<int> getPackButtonBounds(int index) const;
    /** The user's choice for the Get more section (default open); a download in flight shows it open without changing
     *  this. `animate` fades the rows (190 ms) instead of swapping them. */
    void setGetMoreOpen(bool open, bool animate = true);
    bool isGetMoreOpen() const { return getMoreOpen_; }
    /** Whether the GetPack rows are listed now: the choice, or open while a pack downloads. */
    bool isGetMoreShowing() const { return getMoreOpen_ || getMoreForcedOpen_; }
    /** Folds or opens Get more as its heading row does (click, Return). */
    void toggleGetMore();
    /** The choice changed by the user (or setGetMoreOpen with animate); the owner saves it. */
    std::function<void()> onGetMoreChanged;
    const ChevronTurn& getMoreChevron() const;
    float getGetMoreChevronOpenness() const;

    // ---- The user's folders (SoundBrowserFolders.cpp) -----------------------------------------------------------
    enum class FolderAction { Rename, ShowInFinder, ScanAgain, Remove };
    /** Opens the folder chooser; the folder picked is added. */
    void chooseFolderToAdd();
    /** Adds each existing folder to the book and selects the last one added; false when none was new. */
    bool addFolders(const juce::Array<juce::File>& folders);
    /** The right-click menu of a user folder's Place row: Rename, Show in Finder (File Explorer on Windows), Scan
     * again, Remove. */
    juce::PopupMenu buildFolderMenu(int rowIndex) const;
    /** Opens that menu at the pointer (`anchor` empty) or at `anchor`, a screen area. */
    void showFolderMenu(int rowIndex, std::optional<juce::Rectangle<int>> anchor);
    /** Does what a menu item does to the user folder shown at `rowIndex`; false for any other row. */
    bool applyFolderAction(int rowIndex, FolderAction action);
    bool showContextMenuForKeyboardFocus() override;
    /** The inline editor over a folder's name; visible only while renaming. */
    NonModalLabel& getRenameLabel() { return renameLabel_; }
    bool isFolderDropActive() const { return dropActive_; }
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    /** Stat-checks the folders when the app comes back to the front (and when the view shows): a drive that was
     *  unplugged or plugged in rescans, nothing else does. */
    void checkFoldersOnReturn();

    // ---- A sound's menu (SoundBrowserSoundActions.cpp) ----------------------------------------------------------
    enum class SoundAction { ShowInFinder, CopyPath, ToggleFavourite, TogglePreview };
    /** The right-click menu of a Sound row (item ids are SoundAction + 1); empty for every other row. */
    juce::PopupMenu buildSoundMenu(int rowIndex) const;
    /** Opens that menu at the pointer (`anchor` empty) or at `anchor`, a screen area. */
    void showSoundMenu(int rowIndex, std::optional<juce::Rectangle<int>> anchor);
    /** Does what a menu item does to the sound at `rowIndex`; false for any other row or a greyed item. */
    bool applySoundAction(int rowIndex, SoundAction action);
    /** Takes the menu instead of opening it; `pick` is its result callback (0 = dismissed). */
    using SoundMenuHook = std::function<void(juce::PopupMenu&, std::optional<juce::Rectangle<int>> anchor,
                                             std::function<void(int)> pick)>;
    void setSoundMenuHookForTest(SoundMenuHook hook) { soundMenuHook_ = std::move(hook); }
    /** Stands in for the system clipboard. */
    void setClipboardForTest(std::function<void(const juce::String&)> clipboard) { clipboard_ = std::move(clipboard); }

    // Test seams: the native pieces. `picker` answers the folder chooser with a folder (or none); `reveal` stands in
    // for Finder; `foreground` for juce::Process::isForegroundProcess.
    void setFolderPickerForTest(std::function<void(std::function<void(const juce::File&)>)> picker) {
        folderPicker_ = std::move(picker);
    }
    void setRevealForTest(std::function<void(const juce::File&)> reveal) { reveal_ = std::move(reveal); }
    void setForegroundCheckForTest(std::function<bool()> foreground) { foregroundCheck_ = std::move(foreground); }
    void noteAppFocusForTest() { noteAppFocus(); }

    /** The control last asked to take focus by an Up or Down step (the list is this view); headless windows cannot
     *  hold real focus, so tests read it here. */
    juce::Component* lastFocusRequestForTest() const { return lastFocusRequest_; }
    /** Whether Up and Down from `control` reach this view's stepping (it is a key listener there). */
    bool listensForStepKeysForTest(juce::Component& control) const {
        return std::find(reachAttached_.begin(), reachAttached_.end(), &control) != reachAttached_.end();
    }
    /** How many times any view was handed the keyboard while it was being destroyed (it must stay 0). */
    static int focusGainsWhileTearingDownForTest();
    /** Offers `key` to the stepping as `origin`'s key listener: what the peer does before origin's own keyPressed. */
    bool offerStepKeyForTest(const juce::KeyPress& key, juce::Component& origin) {
        return listensForStepKeysForTest(origin) && keyPressed(key, &origin);
    }

    /** Up in the search field: the owner takes focus to the control above the view. Returns true when it did. */
    std::function<bool()> onUpFromSearch;

    void focusSearchField();
    /** The key cap shown in the empty search field: the key that focuses it ("" for none). */
    void setSearchShortcutHint(const juce::String& key);
    void focusList();
    bool isSearchActive() const { return query_.trim().isNotEmpty(); }
    void setQuery(const juce::String& text);
    synth::ui::SearchPillField& getSearchField();

    /** Where the list is: a place id ("" = the Places screen, kFavouritesId, kRecentId, a pack id or "folder:...")
     *  and a '/'-separated folder inside it. `animateDirection` slides the old list out: +1 in, -1 out, 0 fade. */
    void showLocation(const juce::String& placeId, const juce::String& folder, int animateDirection = 0);
    const juce::String& getPlaceId() const { return placeId_; }
    const juce::String& getFolder() const { return folder_; }
    std::vector<PathPart> getPathParts() const;
    juce::String getPathText() const;

    const std::vector<Row>& getRows() const { return rows_; }
    int getSelectedIndex() const { return selected_; }
    void selectRow(int index);
    int getRowIndexAt(juce::Point<int> p) const;
    juce::Rectangle<int> getRowBounds(int index) const;
    /** Where the rows are: under the search, chips, panel and path bar, above the footer. */
    juce::Rectangle<int> listArea() const;
    juce::Rectangle<int> getPathPartBounds(int partIndex) const;
    bool openSelected();
    bool goUp();
    int getScrollOffset() const { return scrollOffset_; }
    synth::ui::WheelScrollRouter& getWheelForTest() noexcept { return wheelScroll_; }

    juce::String getAccessibilityValueText() const;
    bool isListAnimating() const { return listAnim_.isRunning(); }
    void completeListAnimationForTest() { listAnim_.completeForTest(); }
    /** Steps the list's own animation (the Reduce Motion fade of the Get more packs) to `ms` after its start. */
    void stepListAnimationForTest(double ms) { listAnim_.stepForTest(ms); }
    bool isGetMoreFolding() const;
    /** How far up (px) the rows below the Get more heading are held while its packs slide: the pack block's height at
     *  the start of an opening, 0 when landed (and always 0 under Reduce Motion, which only fades the packs). */
    int getMoreFoldShift() const { return foldLayout().shift; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void visibilityChanged() override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void scrollBarMoved(juce::ScrollBar* bar, double newRangeStart) override;
    void soundIndexChanged() override;
    void shapeLibraryChanged() override;
    void shapeLibraryUsed(const synth::shapes::LibraryShape& shape) override;
    void soundPacksChanged() override;
    void soundFoldersChanged() override;
    void globalFocusChanged(juce::Component* focused) override;

    // Rows (SoundBrowserNavigation.cpp)
    void rebuildRows();
    void rebuildPlaceRows(const synth::soundbrowser::SoundSnapshot& snap);
    void rebuildPlaceListing(const synth::soundbrowser::SoundSnapshot& snap, const synth::soundbrowser::SoundFilter&);
    void appendSoundRows(const std::vector<synth::soundbrowser::SoundEntry>& entries);
    juce::String selectionKey(int index) const;
    void restoreSelection(const juce::String& key);
    void navigateTo(const juce::String& placeId, const juce::String& folder, int direction,
                    const juce::String& selectKey);
    juce::String placeNameOf(const juce::String& placeId) const;
    void capturePreviousList();
    void playListMotion(int direction);
    /** Lands a slide or fade in flight, and the Get more fold with it. */
    void landListMotion();
    /** Starts the Get more fold after the rows were rebuilt: a slide on the chevron's clock, a plain fade under
     *  Reduce Motion, nothing when the view is not on screen or Animations is Off. */
    void startFold();
    void endFold();
    void paintFoldedRows(juce::Graphics& g, int width) const;
    struct FoldLayout {
        int heading = -1;     // the Get more row, -1 when the list has none
        int packs = 0;        // pack rows moving: those in rows_ (opening) or in foldPacks_ (closing)
        bool closing = false; // the packs are no longer in rows_
        int shift = 0;        // px the rows below the heading are held up
    };
    FoldLayout foldLayout() const;

    // Shapes (SoundBrowserShapes.cpp)
    void rebuildShapeRows();
    void refreshShapeCache();
    int shapeCount() const;
    void paintShapeRow(juce::Graphics& g, const Row& row, juce::Rectangle<int> area) const;
    juce::String shapeTooltip(const Row& row) const;
    Row makeShapeRow(const synth::shapes::LibraryShape& shape, bool inMixedList) const;
    const synth::shapes::LibraryShape* cachedShape(synth::shapes::ShapeKind kind, bool factory,
                                                   const juce::String& name) const;
    void appendListedRows(const juce::StringArray& ids, const synth::soundbrowser::SoundFilter& filter);
    void deleteShape(const synth::shapes::LibraryShape& shape);
    bool beginShapeRename(int rowIndex);
    void commitShapeRename();
    void selectNearest(int before);
    juce::String favouriteKeyOf(const Row& row) const;
    bool onShapeLibraryRowsShowing() const;

    // Painting (SoundBrowserPainting.cpp)
    void paintRows(juce::Graphics& g, int width) const;
    void paintRow(juce::Graphics& g, const Row& row, int index, juce::Rectangle<int> area) const;
    void paintPackRow(juce::Graphics& g, const Row& row, int index, juce::Rectangle<int> area) const;
    void paintAddFolderRow(juce::Graphics& g, juce::Rectangle<int> area) const;
    void paintPlaceRow(juce::Graphics& g, const Row& row, juce::Rectangle<int> area) const;
    void paintPackHeadingRow(juce::Graphics& g, const Row& row, juce::Rectangle<int> area) const;
    bool activateSelectedAction();
    void paintPathBar(juce::Graphics& g, juce::Colour muted, juce::Colour primary, juce::Colour accent);
    void paintFooter(juce::Graphics& g);
    void paintCompactName(juce::Graphics& g);
    int contentWidth() const;
    void layoutPathParts();
    void updateScrollBar();
    void scrollSelectionIntoView();
    bool setScrollOffset(int offset);

    // Filters (SoundBrowserFilters.cpp)
    void setupFilters();
    void layoutTop();
    void filtersChanged();
    void refreshFilterButton();
    void refreshPlaces();
    int chipRowHeight() const;
    int footerHeight() const;
    /** What gives way in a short column: the footer's mode and the height kept for the list. */
    struct Stack {
        FooterMode footer = FooterMode::Full;
        int listReserve = 0;
    };
    Stack chooseStack(int heightAbove) const;
    void layoutFooter();
    void layoutPanel(int chipHeight);
    void scrollFocusedControlIntoView(juce::Component* focused);
    bool showsFlatResults() const;
    synth::soundbrowser::SoundFilter currentFilter();
    void finishFilterClose();

    // Keyboard reach (SoundBrowserKeyboardReach.cpp)
    bool keyPressed(const juce::KeyPress& key, juce::Component* origin) override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    /** The preview key anywhere in this view (the list, the search box, the panel, the footer). */
    bool handlePreviewKey(const juce::KeyPress& key);
    juce::String previewKeyText() const;
    /** Esc with the panel open closes it (the one place every focus region's Esc ends up); false when it is shut. */
    bool closeFiltersWithEscape(const juce::KeyPress& key);
    /** Tab (the region-cycle key) from the list lands on the footer; Shift+Tab from the footer returns to the list. */
    bool handleFooterTab(const juce::KeyPress& key, bool fromFooter);
    /** Tab from the search box lands on the Filters button; Shift+Tab from Filters returns to the search box.
     *  `fromSearch` is which of the two the key came from. */
    bool handleHeaderTab(const juce::KeyPress& key, bool fromSearch);
    /** The direction of a region-cycle key press (true forward, false back), or nullopt for any other key. */
    std::optional<bool> focusCycleDirection(const juce::KeyPress& key) const;
    std::vector<juce::Component*> headerStops();
    void attachReachListeners();
    void focusStop(juce::Component& stop);
    bool climbToHeader();
    bool atListEnd(int direction) const;
    bool enterFooter();
    void focusListStop(bool selectFirst);
    std::vector<juce::Component*> footerStops();

    // Packs (SoundBrowserPacks.cpp)
    std::vector<synth::soundpacks::SoundPackInstaller::Row>
    offeredPacks(const synth::soundbrowser::SoundSnapshot&) const;
    void appendOfferedPackRows(const synth::soundbrowser::SoundSnapshot& snap, bool places);
    void refreshPackRows();
    void loadPackListIfNeeded();
    juce::String packSignature() const;
    juce::String packTooltip(const Row& row) const;
    bool packButtonHit(int index, juce::Point<int> p) const;

    // A sound's menu and what leaves the view (SoundBrowserSoundActions.cpp)
    juce::PopupMenu makeSoundMenu(int rowIndex, bool previewing) const;
    /** Shows `file` in the file manager; a test-mode run only records it. */
    void revealFile(const juce::File& file);
    void copyText(const juce::String& text);
    int soundRowOfPath(const juce::String& path) const;

    // Folders (SoundBrowserFolders.cpp)
    void setupFolders();
    bool beginRename(int rowIndex);
    void commitRename();
    void endRename();
    void setDropActive(bool active);
    void noteAppFocus();
    void paintDropOutline(juce::Graphics& g) const;

    // Preview (SoundBrowserPreview.cpp)
    void setupPreview();
    void syncFooterToSelection();
    /** The footer line and the Match key switch's tooltip and description for the selected sound; repaints. */
    void refreshMatchKeyHint();
    /** What Match key does to the selected loop right now; empty for any other sound or with Match key off. */
    juce::String selectedMatchKeyText() const;
    /** The footer's second line for a sound: the Match key text, the key line, then where the sound lives. */
    juce::String soundFooterLine(const synth::soundbrowser::SoundEntry& entry, const SoundDetailFields& fields) const;

    // Drag (SoundBrowserDrag.cpp)
    juce::ScaledImage makeSoundDragImage(const juce::String& name) const;

    // Input (SoundBrowserInput.cpp)
    bool handleSearchKey(const juce::KeyPress& key);
    bool moveSelection(int delta);
    void jumpToSearchWith(juce::juce_wchar character);
    void toggleSelectedFavourite();
    void refreshAccessibilityValue();
    void notifySelected();
    juce::String tooltipForRow(int index) const;

    synth::soundbrowser::SoundIndex& index_;
    synth::soundbrowser::SoundLists& lists_;
    synth::shapes::ShapeLibrary* shapeLibrary_ = nullptr;
    std::vector<synth::shapes::LibraryShape> filterShapes_, lfoShapes_; // the library as of the last change
    synth::soundpacks::SoundPackInstaller* installer_ = nullptr;
    synth::soundbrowser::SoundFolderBook* folderBook_ = nullptr;
    juce::String packSignature_;
    bool getMoreOpen_ = true;
    bool getMoreForcedOpen_ = false; // a pack downloads: the rows show whatever the choice is
    std::unique_ptr<ChevronTurn> getMoreTurn_;
    std::function<void(std::function<void(const juce::File&)>)> folderPicker_;
    std::function<void(const juce::File&)> reveal_;
    std::function<void(const juce::String&)> clipboard_;
    SoundMenuHook soundMenuHook_;
    juce::String lastRevealedPath_, lastCopiedText_; // test mode only: what would have left the app
    bool soundMenuOpen_ = false;
    std::function<bool()> foregroundCheck_;
    std::unique_ptr<juce::FileChooser> chooser_;
    NonModalLabel renameLabel_;
    juce::File renaming_;
    std::optional<std::pair<synth::shapes::ShapeKind, juce::String>> renamingShape_; // a saved shape's inline rename
    juce::String pendingSelection_; // a row to select once it exists (a folder just added)
    bool appWasForeground_ = true;
    int packButtonHot_ = -1; // the GetPack row whose button the pointer is over
    bool dropActive_ = false;
    float dropGlow_ = 0.0f;
    synth::ui::AnimationDriver dropAnim_;

    SoundDetailFields detailFields_, previousDetailFields_;
    float detailFade_ = 1.0f;
    synth::ui::AnimationDriver detailAnim_;
    std::unique_ptr<synth::ui::SearchPillField> search_;
    SoundFilterModel filters_;
    SoundFiltersButton filtersButton_;
    SoundFilterChipRow chipRow_;
    juce::Viewport panelHost_;
    SoundFilterPanel filterPanel_{filters_};
    SoundPreviewFooter footer_;
    synth::soundbrowser::SoundPreviewPlayer* previewPlayer_ = nullptr;
    std::uint64_t lastRequestId_ = 0;
    bool filtersOpen_ = false;
    FooterMode footerMode_ = FooterMode::Full;
    int listReserve_ = kMinListRows * kRowHeight; // list height kept before the open panel may take it
    int listTop_ = kSearchHeight + kPathHeight;
    bool animateOffscreenForTest_ = false;
    juce::Component* lastFocusRequest_ = nullptr;
    bool tearingDown_ = false;
    int previewToggles_ = 0;
    ShortcutManager* shortcuts_ = nullptr;
    std::vector<juce::Component*> reachAttached_;
    PanelSlide panelSlide_;
    synth::ui::AnimationDriver panelAnim_;
    juce::ScrollBar scrollBar_{true};
    juce::String query_;
    juce::String placeId_; // "" = Places
    juce::String folder_;
    std::vector<Row> rows_;
    std::vector<PathPart> pathParts_;
    int selected_ = -1;
    int hovered_ = -1;
    int pressedSound_ = -1; // the Sound row under the press, until it becomes a drag or the button goes up
    bool soundDragging_ = false;
    int hoveredPart_ = -1;
    int scrollOffset_ = 0;
    double wheelExact_ = 0.0; // the trackpad's fractional place; the list itself sits on whole pixels
    synth::ui::WheelScrollRouter wheelScroll_;
    juce::String announcedValueText_;

    // The slide (or fade) between two lists: the old one as a picture, the new one live.
    std::optional<juce::VBlankAnimatorUpdater> vblank_;
    synth::ui::AnimationDriver listAnim_;
    juce::Image previousList_;
    float listMotion_ = 1.0f;
    int motionDirection_ = 0;

    // The Get more fold: only the rows below the heading move (Slide, on the chevron's clock) or fade (Fade, under
    // Reduce Motion). foldPacks_ holds the pack rows of a fold that is closing, which rows_ no longer has.
    enum class FoldMode { None, Slide, Fade };
    FoldMode foldMode_ = FoldMode::None;
    std::vector<Row> foldPacks_;
    float foldFade_ = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundBrowserComponent)
};

} // namespace synth::ui
