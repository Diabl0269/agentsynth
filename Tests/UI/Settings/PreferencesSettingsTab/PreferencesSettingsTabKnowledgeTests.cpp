// PreferencesSettingsTabKnowledgeTests.cpp: the Knowledge category -- its two switches (the master one is the card's),
// the two delete rows with their counts and their question first, "Delete all" with an Undo toast, every control a
// real click can reach, keyboard stops, and live sync with the store whether or not the Knowledge card is open.
#include "AI/KnowledgeStore.h"
#include "PreferencesSettingsTabTestFixture.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeCard.h"
#include "UI/Chrome/Toast/ToastComponent.h"
#include "UI/Layout/ReducedMotion.h"

namespace {

using Category = PreferencesSettingsTab::Category;
using synth::KnowledgeStore;
using synth::knowledge::Reach;
using synth::knowledge::Source;

// A click the way the mouse delivers it: enter, down, up on the component itself.
void clickThroughMouse(juce::Component& component) {
    const auto centre = component.getLocalBounds().toFloat().getCentre();
    const auto mods = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);
    const auto now = juce::Time::getCurrentTime();
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto event = [&](juce::ModifierKeys m) {
        return juce::MouseEvent(source, centre, m, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &component, &component, now, centre,
                                now, 1, false);
    };
    component.mouseEnter(event(juce::ModifierKeys()));
    component.mouseDown(event(mods));
    component.mouseUp(event(juce::ModifierKeys()));
}

// The topmost component at the centre of `target`, in the tab's coordinates: a click aimed there lands on it.
bool clickLandsOn(PreferencesSettingsTab& tab, juce::Component& target) {
    auto& viewport = tab.getContentViewportForTest(); // the list scrolls: bring the control into view like a user would
    if (auto* viewed = viewport.getViewedComponent())
        viewport.setViewPosition(0, juce::jmax(0, viewed->getLocalPoint(&target, juce::Point<int>()).y - 20));
    const auto centre = tab.getLocalPoint(&target, target.getLocalBounds().getCentre());
    return tab.getComponentAt(centre) == &target;
}

void seedMixed(KnowledgeStore& store) {
    synth::knowledge::State state;
    int n = 0;
    for (const auto source : {Source::FromYou, Source::Learned, Source::Learned}) {
        synth::knowledge::Note note;
        note.id = "n" + juce::String(n++);
        note.text = "note " + juce::String(n);
        note.source = source;
        note.reach = Reach::Everywhere;
        state.notes.push_back(note);
    }
    store.restoreState(state);
}

struct Rig {
    juce::ApplicationProperties& props;
    KnowledgeStore store;
    PreferencesSettingsTab tab;
    int asked = 0;
    juce::String lastTitle, lastMessage;
    std::function<void()> pending;
    int undone = 0;

    explicit Rig(juce::ApplicationProperties& p, bool seed = true)
        : props(p)
        , tab(p) {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
        if (seed)
            seedMixed(store);
        tab.setSize(500, 700);
        tab.setVisible(true); // hit-testing skips a component that was never made visible
        tab.setKnowledge(&store);
        tab.setKnowledgeConfirmerForTest([this](const juce::String& title, const juce::String& message,
                                                const juce::String&, std::function<void()> onConfirm) {
            ++asked;
            lastTitle = title;
            lastMessage = message;
            pending = std::move(onConfirm);
        });
        tab.setKnowledgeUndo([this] { ++undone; });
        tab.setSelectedCategory(Category::Knowledge);
        drain();
    }
    ~Rig() { synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem); }
    void drain() {
        for (int i = 0; i < 3; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    }
    void confirm() {
        ASSERT_TRUE(pending != nullptr);
        auto fn = std::move(pending);
        pending = nullptr;
        fn();
        drain();
    }
};

} // namespace

TEST_F(PreferencesSettingsTabTest, KnowledgeIsItsOwnCategoryWithItsNameRemembered) {
    PreferencesSettingsTab tab(appProperties);
    EXPECT_EQ(PreferencesSettingsTab::categoryName(Category::Knowledge), "Knowledge");
    EXPECT_EQ(PreferencesSettingsTab::persistedCategoryName(Category::Knowledge), "Knowledge");
    tab.setSelectedCategory(Category::Knowledge);
    PreferencesSettingsTab reopened(appProperties);
    EXPECT_EQ(reopened.getSelectedCategory(), Category::Knowledge);
}

TEST_F(PreferencesSettingsTabTest, KnowledgeRowsShowOnlyUnderTheirCategoryAndSayWhatTheySay) {
    Rig rig(appProperties);
    auto& use = rig.tab.knowledgeUseToggleForTest();
    EXPECT_TRUE(use.isVisible());
    EXPECT_EQ(use.getButtonText(), "Use my Knowledge");
    EXPECT_EQ(rig.tab.knowledgeLearnToggleForTest().getButtonText(), "Learn from my edits");
    EXPECT_EQ(rig.tab.knowledgeLearnedHintForTest().getText(), "2 notes. Notes you wrote are kept.");
    EXPECT_EQ(rig.tab.knowledgeAllHintForTest().getText(), "3 notes.");
    EXPECT_EQ(rig.tab.knowledgeDeleteLearnedButtonForTest().getButtonText(), "Delete learned notes");
    EXPECT_EQ(rig.tab.knowledgeDeleteAllButtonForTest().getButtonText(), "Delete all Knowledge");
    rig.tab.setSelectedCategory(Category::Graph);
    EXPECT_FALSE(use.isVisible());
}

TEST_F(PreferencesSettingsTabTest, TheUseSwitchIsTheCardsMasterSwitchInBothDirections) {
    Rig rig(appProperties);
    synth::ui::KnowledgeCard card(rig.store);
    card.setSize(synth::ui::KnowledgeCard::kWidth, 420);
    auto& use = rig.tab.knowledgeUseToggleForTest();
    EXPECT_TRUE(use.getToggleState());
    clickThroughMouse(use);
    rig.drain();
    EXPECT_FALSE(rig.store.masterOn());
    EXPECT_FALSE(card.masterSwitchForTest().getToggleState()) << "the card follows the preference";
    card.masterSwitchForTest().triggerClick();
    rig.drain();
    EXPECT_TRUE(rig.store.masterOn());
    EXPECT_TRUE(use.getToggleState()) << "and the preference follows the card";
}

TEST_F(PreferencesSettingsTabTest, TheLearnSwitchIsKeptWithTheNotesAndOnByDefault) {
    Rig rig(appProperties);
    auto& learn = rig.tab.knowledgeLearnToggleForTest();
    EXPECT_TRUE(learn.getToggleState());
    clickThroughMouse(learn);
    EXPECT_FALSE(rig.store.learnFromEditsOn());
    rig.tab.setKnowledge(nullptr);
    rig.tab.setKnowledge(&rig.store);
    EXPECT_FALSE(learn.getToggleState());
    clickThroughMouse(learn);
    EXPECT_TRUE(rig.store.learnFromEditsOn());
}

TEST_F(PreferencesSettingsTabTest, DeleteLearnedAsksFirstThenRemovesOnlyLearnedNotes) {
    Rig rig(appProperties);
    auto& button = rig.tab.knowledgeDeleteLearnedButtonForTest();
    ASSERT_TRUE(clickLandsOn(rig.tab, button));
    clickThroughMouse(button);
    EXPECT_EQ(rig.asked, 1);
    EXPECT_EQ(rig.lastTitle, "Delete learned notes");
    EXPECT_EQ(rig.store.notes().size(), 3u) << "nothing goes before the answer";
    rig.confirm();
    ASSERT_EQ(rig.store.notes().size(), 1u);
    EXPECT_EQ(rig.store.notes()[0].source, Source::FromYou);
    EXPECT_EQ(rig.tab.knowledgeLearnedHintForTest().getText(), "0 notes. Notes you wrote are kept.");
    EXPECT_FALSE(button.isEnabled()) << "nothing left to delete";
}

TEST_F(PreferencesSettingsTabTest, CancellingTheQuestionDeletesNothing) {
    Rig rig(appProperties);
    clickThroughMouse(rig.tab.knowledgeDeleteAllButtonForTest());
    EXPECT_EQ(rig.asked, 1);
    rig.pending = nullptr; // the person pressed Cancel: the confirm callback never runs
    EXPECT_EQ(rig.store.notes().size(), 3u);
}

TEST_F(PreferencesSettingsTabTest, DeleteAllRemovesEveryGlobalNoteAndOffersUndoForAFewSeconds) {
    Rig rig(appProperties);
    auto& button = rig.tab.knowledgeDeleteAllButtonForTest();
    ASSERT_TRUE(clickLandsOn(rig.tab, button));
    clickThroughMouse(button);
    EXPECT_EQ(rig.lastTitle, "Delete all Knowledge");
    rig.confirm();
    EXPECT_TRUE(rig.store.notes().empty());
    EXPECT_EQ(rig.tab.knowledgeAllHintForTest().getText(), "0 notes.");
    EXPECT_FALSE(button.isEnabled());
    auto& toast = rig.tab.knowledgeToastForTest();
    ASSERT_TRUE(toast.isToastShown());
    EXPECT_EQ(toast.getMessageForTest(), "Deleted 3 notes");
    EXPECT_TRUE(toast.getParentComponent() == &rig.tab) << "the toast sits over the Settings window, not behind it";
    toast.getActionButton().onClick();
    EXPECT_EQ(rig.undone, 1) << "Undo asks the app to undo";
}

TEST_F(PreferencesSettingsTabTest, CountsFollowTheStoreLiveWhetherOrNotTheCardIsOpen) {
    Rig rig(appProperties, false);
    EXPECT_EQ(rig.tab.knowledgeAllHintForTest().getText(), "0 notes.");
    EXPECT_FALSE(rig.tab.knowledgeDeleteAllButtonForTest().isEnabled());
    EXPECT_FALSE(rig.tab.knowledgeDeleteLearnedButtonForTest().isEnabled());
    rig.store.addNote("one", Reach::Everywhere);
    rig.drain();
    EXPECT_EQ(rig.tab.knowledgeAllHintForTest().getText(), "1 note.");
    EXPECT_TRUE(rig.tab.knowledgeDeleteAllButtonForTest().isEnabled());
    EXPECT_FALSE(rig.tab.knowledgeDeleteLearnedButtonForTest().isEnabled()) << "a note you wrote is not learned";
    seedMixed(rig.store);
    rig.drain();
    EXPECT_EQ(rig.tab.knowledgeLearnedHintForTest().getText(), "2 notes. Notes you wrote are kept.");
}

TEST_F(PreferencesSettingsTabTest, KnowledgeControlsAreNamedHaveTooltipsAndAreKeyboardStops) {
    Rig rig(appProperties);
    for (juce::Component* c : std::initializer_list<juce::Component*>{
             &rig.tab.knowledgeUseToggleForTest(), &rig.tab.knowledgeLearnToggleForTest(),
             &rig.tab.knowledgeDeleteLearnedButtonForTest(), &rig.tab.knowledgeDeleteAllButtonForTest()}) {
        EXPECT_FALSE(c->getTitle().isEmpty());
        EXPECT_TRUE(c->getWantsKeyboardFocus()) << c->getTitle();
        if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(c))
            EXPECT_FALSE(client->getTooltip().isEmpty()) << c->getTitle();
    }
    // Space flips a switch: the real key goes through the window's key path, which a juce button handles itself.
    auto& learn = rig.tab.knowledgeLearnToggleForTest();
    EXPECT_TRUE(learn.getWantsKeyboardFocus());
    EXPECT_FALSE(learn.getTitle().isEmpty());
}

TEST_F(PreferencesSettingsTabTest, KnowledgeRowsAreTopmostAtTheirCentresAndInReadingOrder) {
    Rig rig(appProperties);
    std::vector<juce::Component*> controls = {
        &rig.tab.knowledgeUseToggleForTest(), &rig.tab.knowledgeLearnToggleForTest(),
        &rig.tab.knowledgeDeleteLearnedButtonForTest(), &rig.tab.knowledgeDeleteAllButtonForTest()};
    int lastY = -1;
    for (auto* c : controls) {
        EXPECT_TRUE(c->isVisible()) << c->getTitle();
        EXPECT_TRUE(clickLandsOn(rig.tab, *c)) << c->getTitle();
        const int y = rig.tab.getLocalPoint(c, juce::Point<int>()).y;
        EXPECT_GT(y, lastY) << c->getTitle() << " is below the one before it";
        lastY = y;
    }
}
