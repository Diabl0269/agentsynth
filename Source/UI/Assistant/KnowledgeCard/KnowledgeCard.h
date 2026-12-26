#pragma once

// KnowledgeCard.h -- the Knowledge card: the popover that opens out of the AI panel's Knowledge button. It lists the
// notes the assistant reads with each request (a switch, the words, a reach badge, a source badge, edit and remove),
// has the master "Use my Knowledge" switch, a search field with Import... beside it, an add field with a reach choice,
// and a live last line saying what is sent.
// Changes go through the KnowledgeStore, so each is one undo step. docs/ai/knowledge.md.
#include "AI/KnowledgeStore.h"
#include "UI/Assistant/KnowledgeCard/HeightGlide.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeCardRow.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeImport.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeSwitch.h"
#include "UI/Assistant/KnowledgeCard/NoteTextEditor.h"
#include "UI/Chrome/Toast/ToastComponent.h"
#include "UI/Layout/ExitEnterList/ExitEnterListMotion.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/PopoverContent.h"
#include "UI/Layout/ScrollTween.h"
#include "UI/Layout/SearchPillField.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::ui {

class KnowledgeCard
    : public juce::Component
    , public PopoverContent
    , public AppUndoAware
    , private juce::ChangeListener {
public:
    static constexpr int kWidth = 360;
    static constexpr int kVisibleRows = 5;

    explicit KnowledgeCard(KnowledgeStore& store);
    ~KnowledgeCard() override;

    bool growsFromOpener() const override { return true; }
    void onPopoverCancel() override {}
    /** The store has already told the card (an undo step swaps the state through it), so there is nothing more to read.
     */
    void appUndoneOrRedone() override { refresh(); }

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void lookAndFeelChanged() override;
    void parentHierarchyChanged() override;

    /** Puts keyboard focus on the master switch, where the card's Tab order starts. */
    void focusFirstControl();

    /** Import... was pressed: the opener asks for a file, imports it and calls showImportOutcome(). */
    std::function<void()> onImport;
    /** Says what an import did in a toast over the list (with Undo when notes came in) and takes the view and the
     *  keyboard to the first new note. */
    void showImportOutcome(const KnowledgeImportOutcome& outcome);

    // ---- Test seams ----
    int rowCountForTest() const noexcept { return rows_.size(); }
    KnowledgeCardRow* rowForTest(int index) { return rows_[index]; }
    KnowledgeCardRow* rowForIdForTest(const juce::String& id);
    KnowledgeSwitch& masterSwitchForTest() noexcept { return master_; }
    NoteTextEditor& addFieldForTest() noexcept { return addField_; }
    int addFieldHeightForTest() const { return addGlide_.value(); }
    void finishGlidesForTest();
    juce::Button& addButtonForTest() noexcept;
    juce::Button& reachChipForTest() noexcept { return reachChip_; }
    SearchPillField& searchForTest() noexcept { return search_; }
    juce::String summaryTextForTest() const { return summary_.getText(); }
    juce::String subtitleTextForTest() const { return subtitle_.getText(); }
    juce::String titleTextForTest() const { return title_.getText(); }
    bool emptyMessageShownForTest() const { return emptyFade_.isShown(); }
    juce::Button& importButtonForTest() noexcept { return importButton_; }
    ToastComponent& toastForTest() noexcept { return toast_; }
    ScrollTweenRunner& scrollFlyForTest() noexcept { return scrollFly_; }
    ExitEnterListMotion* rowMotionForTest() { return motion_.get(); }
    void forceRowMotionForTest(bool on) noexcept { motionForced_ = on; }
    juce::Viewport& listViewportForTest() noexcept { return viewport_; }
    /** The row that is the list's Tab stop now (its id), empty with no rows. */
    juce::String activeRowIdForTest() const { return activeId_; }
    int listHeightForTest() const { return viewport_.getHeight(); }

private:
    class AddButton;

    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
    void refresh(bool allowMotion = true);
    void layoutRows();
    void rowHeightMoved(KnowledgeCardRow& row);
    void addTextChanged();
    void applyTheme();
    void syncRoving();
    void stepRow(const KnowledgeCardRow& from, int direction);
    void addNote();
    void refreshAddState();
    void focusAfterRemoval(int removedIndex);
    bool canAnimateRows() const;
    void playRowMotion(juce::Image before, float beforeScale, const std::vector<ExitEnterListRow>& beforeRows,
                       const std::vector<juce::String>& startKeys, bool notesChanged);
    std::vector<ExitEnterListRow> rowRects() const;
    juce::Image listPicture(float& scaleOut);
    void revealRow(const juce::String& id, bool atTop);
    bool matchesSearch(const knowledge::Note& note) const;

    KnowledgeStore& store_;
    juce::Label title_{{}, "Knowledge"};
    KnowledgeSwitch master_;
    juce::Label subtitle_;
    SearchPillField search_;
    juce::TextButton importButton_{"Import..."};
    juce::Viewport viewport_;
    juce::Component content_;
    juce::Label emptyMessage_;
    FadeVisibility emptyFade_{&emptyMessage_};
    ScrollTweenRunner scrollFly_;
    juce::OwnedArray<KnowledgeCardRow> rows_;
    NoteTextEditor addField_;
    HeightGlide addGlide_{*this};
    bool layingOut_ = false;
    juce::TextButton reachChip_;
    std::unique_ptr<AddButton> addButton_;
    juce::Label summary_;
    knowledge::Reach addReach_ = knowledge::Reach::Everywhere;
    juce::String activeId_;
    std::unique_ptr<ExitEnterListMotion> motion_;
    bool motionForced_ = false;
    ToastComponent toast_;
    ExitEnterListArrivals arrivals_; // the notes added while the card is open
};

} // namespace synth::ui
