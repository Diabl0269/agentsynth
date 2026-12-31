// AllEqsTrackList.h -- the EQ list at the left of the All EQs window (docs/layout/visualizers.md#the-track-list): which
// EQ to edit and which channels to see behind it.
#pragma once

#include "EqTrackListHost.h"
#include "EqTrackListRow.h"
#include "UI/Layout/SidePane/SidePane.h"
#include "UI/ModuleViews/EQScan/EqScanView.h"
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

class EqScanResultLine;
class KeyedRows;
class SearchPillField;

/** Message thread only. Rows live by key, so a change of the project moves and fades them and keeps the cursor. */
class AllEqsTrackList
    : public juce::Component
    , public SidePaneContent
    , private EQCompareModel::Listener {
public:
    static constexpr int kWidth = 305; // with the pane's border
    static constexpr int kFilterHeight = 42;
    static constexpr int kHeaderHeight = 30;
    static constexpr int kPlayingHeight = 28;
    static constexpr int kRowHeight = 27;
    static constexpr const char* kPlayingKey = "playing";

    /** `host` must outlive this. Empty until the first refresh(). */
    explicit AllEqsTrackList(EqTrackListHost& host);
    ~AllEqsTrackList() override;

    /** Asks the host for everything again and binds every row anew. */
    void refresh();
    /** Every row stops listening to its EQ and drops its node, until the next refresh(). Before any node goes. */
    void letGo();
    /** The boxes show and change the ticks of `model`; null: no boxes. It must outlive this or be replaced first. */
    void followCompare(EQCompareModel* model);

    /** The counts on the rows and the lines at the foot. */
    void showScan(const EqScanListLook& scan);
    /** The channels that can be compared with the edited one now, buses and folders aside. */
    std::vector<synth::CompareRow> comparableTracks() const;
    /** A row's count was pressed; its strip. */
    std::function<void(const juce::String& strip)> onShowPlaces;
    /** The count on the row of `strip`; null while there is none to press. */
    EqClashCount* findCount(const juce::String& strip) const;
    EqScanResultLine& getScanResult() noexcept { return *scanResult_; }

    /** The rows of the last refresh(), filter or not: after a removal still the order from before it. */
    const EqDirectory& getDirectory() const noexcept { return directory_; }

    /** Gives the rows the keyboard, the cursor on the edited EQ when it had no place yet. */
    void focusRows();
    bool rowsHaveFocus() const;

    SearchPillField& getFilter() noexcept { return *filter_; }
    juce::Component& getRowsArea() noexcept;
    EqTrackListRow& getPlayingRow() noexcept { return *playing_; }
    /** Null when the filter hides it or there is none. */
    EqTrackListRow* findRow(const juce::String& key) const;
    /** The keys of the listed rows, top to bottom. */
    std::vector<juce::String> listedKeys() const;
    const juce::String& getCursor() const noexcept { return cursor_; }

    juce::Component& getPaneComponent() override { return *this; }
    juce::String getPaneTitle() const override { return "Track list"; }

    void resized() override;
    void paint(juce::Graphics& g) override;

private:
    class Rows; // the one Tab stop: the "Playing" line and the scrolling rows

    void compareChanged() override;
    void rebuild(bool animate);
    void layOutRows();
    EqTrackListRow::Look lookOf(const EqDirectoryRow& row) const;
    EqTrackListRow::Look playingLook() const;
    std::optional<std::vector<juce::String>> stripsOf(const juce::String& compareId) const;
    void wire(EqTrackListRow& row, const juce::String& key);

    // ---- AllEqsTrackListKeyboard.cpp ----
    bool rowKeyPressed(const juce::KeyPress& key);
    std::vector<juce::String> cursorStops() const;
    void moveCursorTo(const juce::String& key, bool byKeyboard);
    void showCursor();
    juce::String startRow() const;
    EqTrackListRow* rowUnderCursor() const;
    void setTicked(const EqTrackListRow& row, bool ticked);
    void toggleTick(const juce::String& key);
    bool countKeyPressed(const juce::KeyPress& key);
    bool countHasFocus() const;

    void later(std::function<void(EqTrackListHost&)> action);

    EqTrackListHost& host_;
    EqDirectory directory_;
    juce::String edited_;
    EQCompareModel* compare_ = nullptr;
    std::unique_ptr<SearchPillField> filter_;
    std::unique_ptr<Rows> rows_;
    std::unique_ptr<EqTrackListRow> playing_;
    std::unique_ptr<KeyedRows> content_;
    juce::Viewport viewport_;
    std::unique_ptr<EqScanResultLine> scanResult_;
    EqScanListLook scan_;
    juce::String cursor_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AllEqsTrackList)
};

} // namespace synth::ui
