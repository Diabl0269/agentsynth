#include "AI/KnowledgeStore.h"
#include "PreferencesSettingsTab.h"
#include "PreferencesSettingsTabInternal.h"
#include "UI/Chrome/Toast/ToastComponent.h"

// Concern: the Knowledge category (docs/ai/knowledge.md, docs/layout/settings-preferences.md): the two switches ("Use
// my Knowledge" is the card's master switch, "Learn from my edits" is kept with the notes), the two delete rows and the
// footer. Every value lives in the KnowledgeStore, so the rows follow the card live and the card follows them. A delete
// asks first; "Delete all" says how many notes went in a toast with Undo (the Settings window sits over the app's own
// toast, so the tab hosts one).

namespace {

constexpr int kRowHeight = 24;
constexpr int kButtonWidth = 150;
constexpr int kToastBottomMargin = 12;

juce::String notesWord(int count) { return juce::String(count) + (count == 1 ? " note" : " notes"); }

// The default way to ask: the app's alert, its first button the one that deletes.
void askWithAlert(const juce::String& title, const juce::String& message, const juce::String& confirmLabel,
                  std::function<void()> onConfirm) {
    const auto options = juce::MessageBoxOptions()
                             .withIconType(juce::MessageBoxIconType::QuestionIcon)
                             .withTitle(title)
                             .withMessage(message)
                             .withButton(confirmLabel)
                             .withButton("Cancel");
    juce::AlertWindow::showAsync(options, [onConfirm = std::move(onConfirm)](int result) {
        if (result == 1 && onConfirm)
            onConfirm();
    });
}

} // namespace

synth::ui::ToastComponent& PreferencesSettingsTab::knowledgeToastForTest() { return *knowledgeToast_; }

void PreferencesSettingsTab::setupKnowledgeControls() {
    contentHost.addAndMakeVisible(knowledgeUseToggle);
    knowledgeUseToggle.setTitle("Use my Knowledge");
    knowledgeUseToggle.setTooltip("The same switch as on the Knowledge card. Off: no notes are sent from any song.");
    knowledgeUseToggle.onClick = [this] {
        if (knowledge_ != nullptr)
            knowledge_->setMasterOn(knowledgeUseToggle.getToggleState());
    };
    contentHost.addAndMakeVisible(knowledgeUseHint);
    knowledgeUseHint.setText("Off: no notes are sent from any song.", juce::dontSendNotification);
    styleMutedHintLabel(knowledgeUseHint);

    contentHost.addAndMakeVisible(knowledgeLearnToggle);
    knowledgeLearnToggle.setTitle("Learn from my edits");
    knowledgeLearnToggle.setTooltip("Lets the assistant write new Learned notes from how you edit. Off: none are "
                                    "added. The ones you have stay.");
    knowledgeLearnToggle.onClick = [this] {
        if (knowledge_ != nullptr)
            knowledge_->setLearnFromEditsOn(knowledgeLearnToggle.getToggleState());
    };
    contentHost.addAndMakeVisible(knowledgeLearnHint);
    knowledgeLearnHint.setText("Off: no new learned notes. The ones you have stay.", juce::dontSendNotification);
    styleMutedHintLabel(knowledgeLearnHint);

    for (auto* label : {&knowledgeLearnedLabel, &knowledgeAllLabel}) {
        contentHost.addAndMakeVisible(*label);
        label->setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    }
    knowledgeLearnedLabel.setText("Learned notes", juce::dontSendNotification);
    knowledgeAllLabel.setText("Everything", juce::dontSendNotification);
    for (auto* hint : {&knowledgeLearnedHint, &knowledgeAllHint}) {
        contentHost.addAndMakeVisible(*hint);
        styleMutedHintLabel(*hint);
    }

    contentHost.addAndMakeVisible(knowledgeDeleteLearnedButton);
    knowledgeDeleteLearnedButton.setTitle("Delete learned notes");
    knowledgeDeleteLearnedButton.setTooltip("Removes the notes the assistant learned. Notes you wrote are kept. Asks "
                                            "first.");
    knowledgeDeleteLearnedButton.onClick = [this] { askKnowledgeDelete(false); };
    contentHost.addAndMakeVisible(knowledgeDeleteAllButton);
    knowledgeDeleteAllButton.setTitle("Delete all Knowledge");
    knowledgeDeleteAllButton.setTooltip("Removes every note that applies to all songs, yours and learned. Asks first. "
                                        "Undo brings them back for a few seconds.");
    knowledgeDeleteAllButton.onClick = [this] { askKnowledgeDelete(true); };

    contentHost.addAndMakeVisible(knowledgeFooter);
    knowledgeFooter.setText("The assistant reads only the notes that are on, with each request. Nothing else leaves "
                            "your computer.",
                            juce::dontSendNotification);
    styleMutedHintLabel(knowledgeFooter);

    knowledgeToast_ = std::make_unique<synth::ui::ToastComponent>();
    addChildComponent(*knowledgeToast_);
    knowledgeConfirmer_ = askWithAlert;
    syncKnowledgeFromStore();
    setupCategorySelector(); // Chained here, the constructor is baselined
}

void PreferencesSettingsTab::setKnowledge(synth::KnowledgeStore* store) {
    if (knowledge_ == store)
        return;
    if (knowledge_ != nullptr)
        knowledge_->removeChangeListener(this);
    knowledge_ = store;
    if (knowledge_ != nullptr)
        knowledge_->addChangeListener(this);
    syncKnowledgeFromStore();
}

// The switches, the counts and the buttons' enabled state, read from the store. Runs on every change the store makes
// (the card's edits, an undo, a delete here), so the rows are right whether or not the card is open.
void PreferencesSettingsTab::syncKnowledgeFromStore() {
    const bool have = knowledge_ != nullptr;
    const int learned = have ? knowledge_->learnedCount() : 0;
    const int all = have ? knowledge_->globalCount() : 0;
    knowledgeUseToggle.setToggleState(have ? knowledge_->masterOn() : true, juce::dontSendNotification);
    knowledgeLearnToggle.setToggleState(have ? knowledge_->learnFromEditsOn() : true, juce::dontSendNotification);
    knowledgeUseToggle.setEnabled(have);
    knowledgeLearnToggle.setEnabled(have);
    knowledgeLearnedHint.setText(notesWord(learned) + ". Notes you wrote are kept.", juce::dontSendNotification);
    knowledgeAllHint.setText(notesWord(all) + ".", juce::dontSendNotification);
    knowledgeDeleteLearnedButton.setEnabled(learned > 0);
    knowledgeDeleteAllButton.setEnabled(all > 0);
}

void PreferencesSettingsTab::askKnowledgeDelete(bool everything) {
    if (knowledge_ == nullptr || !knowledgeConfirmer_)
        return;
    const int count = everything ? knowledge_->globalCount() : knowledge_->learnedCount();
    if (count == 0)
        return;
    const juce::String title = everything ? "Delete all Knowledge" : "Delete learned notes";
    const juce::String message = everything
                                     ? "Delete all " + notesWord(count) +
                                           " that apply to every song, the ones you "
                                           "wrote too? Notes for a single song stay."
                                     : "Delete " + notesWord(count) + " the assistant learned? Notes you wrote stay.";
    knowledgeConfirmer_(title, message, "Delete", [this, everything] {
        if (knowledge_ == nullptr)
            return;
        if (!everything) {
            knowledge_->removeLearnedNotes();
            return;
        }
        const int gone = knowledge_->removeAllGlobalNotes();
        knowledgeToast_->placeIn(getLocalBounds().withTrimmedBottom(kToastBottomMargin));
        knowledgeToast_->toFront(false);
        knowledgeToast_->show(
            "Deleted " + notesWord(gone), "Undo",
            [this] {
                if (knowledgeUndo_)
                    knowledgeUndo_();
            },
            "Bring the deleted notes back");
    });
}

void PreferencesSettingsTab::layoutKnowledgeGroup(int& y, int contentWidth, bool previousGroupWasVisible,
                                                  const GroupMatchFn& groupMatches,
                                                  const SetVisibleFn& setGroupVisible) {
    enterCategory(Category::Knowledge, y);
    const std::initializer_list<juce::Component*> switches = {&knowledgeUseToggle, &knowledgeUseHint,
                                                              &knowledgeLearnToggle, &knowledgeLearnHint};
    const std::initializer_list<juce::Component*> rows = {
        &knowledgeLearnedLabel, &knowledgeLearnedHint, &knowledgeDeleteLearnedButton,
        &knowledgeAllLabel,     &knowledgeAllHint,     &knowledgeDeleteAllButton,
        &knowledgeFooter};
    const bool switchesVisible = groupMatches(switches);
    setGroupVisible(switches, switchesVisible);
    const bool rowsVisible = groupMatches(rows);
    setGroupVisible(rows, rowsVisible);
    bool previous = previousGroupWasVisible;
    auto divider = [&] {
        if (!previous)
            return;
        y += 10;
        dividerBounds.push_back(juce::Rectangle<int>{0, y, contentWidth, 1});
        y += 11;
    };
    if (switchesVisible) {
        divider();
        previous = true;
        knowledgeUseToggle.setBounds(0, y, contentWidth, kRowHeight);
        y += kRowHeight;
        knowledgeUseHint.setBounds(24, y, contentWidth - 24, kHintHeight);
        y += kHintHeight;
        knowledgeLearnToggle.setBounds(0, y, contentWidth, kRowHeight);
        y += kRowHeight;
        knowledgeLearnHint.setBounds(24, y, contentWidth - 24, kHintHeight);
        y += kHintHeight;
    }
    if (!rowsVisible)
        return;
    divider();
    const int labelWidth = juce::jmax(0, contentWidth - kButtonWidth - 8);
    knowledgeLearnedLabel.setBounds(0, y, labelWidth, kRowHeight);
    knowledgeDeleteLearnedButton.setBounds(contentWidth - kButtonWidth, y, kButtonWidth, kRowHeight);
    y += kRowHeight;
    knowledgeLearnedHint.setBounds(0, y, contentWidth, kHintHeight);
    y += kHintHeight;
    knowledgeAllLabel.setBounds(0, y, labelWidth, kRowHeight);
    knowledgeDeleteAllButton.setBounds(contentWidth - kButtonWidth, y, kButtonWidth, kRowHeight);
    y += kRowHeight;
    knowledgeAllHint.setBounds(0, y, contentWidth, kHintHeight);
    y += kHintHeight;
    knowledgeFooter.setBounds(0, y, contentWidth, kHintHeight);
    y += kHintHeight;
}
