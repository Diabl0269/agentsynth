// AIChatComponentAddContextTests.cpp
// What the + menu adds beyond the selection and Point: presets, samples and the whole project as chips (added in
// order, none twice, at most eight, removed by their x, kept by the poll, taken by Send and put back by Try again), the
// whole project making the message an edit request on a local model, the menu's seven items with their submenus and
// disabled empty lines, and an earlier AI card picked from it becoming the card quote.

#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentCardReply.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentWordReply.h"
#include "UI/Assistant/AIChatComponent/AddContextButton.h"
#include "UI/Assistant/AIChatComponent/ChatNameLinks.h"

namespace {

using synth::AIChatComponent;
namespace sc = synth::selectionctx;

constexpr const char* kOscillatorPlan = R"({"nodes":[{"id":1,"type":"Oscillator"},{"id":2,"type":"Audio Output"}],)"
                                        R"("connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0}]})";

// Records what a local request carried: its text and whether it asked for the structured (edit) answer.
class AddProvider : public plan_rig::PlanProvider {
public:
    RequestId sendCapabilityRequest(const juce::String& capability, const juce::var& body,
                                    CompletionCallback callback) override {
        prompts.add(body.getProperty("userPrompt", {}).toString());
        return PlanProvider::sendCapabilityRequest(capability, body, std::move(callback));
    }
    juce::StringArray prompts;
};

struct AddRig : plan_rig::PlanRig {
    explicit AddRig(bool hosted = true)
        : PlanRig(hosted) {
        auto owned = std::make_unique<AddProvider>();
        replies = owned.get();
        replies->hosted = hosted;
        replies->answer = "Sure.";
        service.setProvider(std::move(owned));
        chat->refreshModels();
        chat->setSelectionProvider([this] { return selected; });
    }
    AIChatComponent::SelectionChips& chips() { return chat->selectionChips(); }
    void typeAndSend(const juce::String& text) {
        chat->getInputFieldForTesting().setText(text);
        chat->triggerSend();
        synth::test::waitUntil([&] { return !chat->isWaiting(); });
    }
    sc::Snapshot selected;
    AddProvider* replies = nullptr;
};

// The item `text` of `menu` (an empty item when absent).
juce::PopupMenu::Item itemOf(const juce::PopupMenu& menu, const juce::String& text) {
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text == text)
            return it.getItem();
    return {};
}

juce::StringArray labelsOf(const juce::PopupMenu& menu) {
    juce::StringArray out;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (!it.getItem().isSeparator)
            out.add(it.getItem().text);
    return out;
}

// The submenu reached by following `path` from the + menu, as the pointer would open it.
juce::PopupMenu submenuAt(AIChatComponent::SelectionChips& chips, std::initializer_list<const char*> path) {
    auto menu = chips.addContext->buildMenu();
    for (const auto* step : path) {
        const auto item = itemOf(menu, step);
        EXPECT_NE(item.subMenu, nullptr) << step << " is a submenu";
        if (item.subMenu == nullptr)
            return {};
        menu = *item.subMenu;
    }
    return menu;
}

void pick(AIChatComponent::SelectionChips& chips, std::initializer_list<const char*> path, const juce::String& last) {
    const auto item = itemOf(submenuAt(chips, path), last);
    ASSERT_TRUE(item.action != nullptr) << last;
    item.action();
}

void wireSources(AIChatComponent::SelectionChips& chips) {
    chips.sources.presets = [] {
        return std::vector<AIChatComponent::SelectionChips::PresetChoice>{
            {"Night Bass", "Bass", "modules: Saw, Filter"},
            {"Sub Wobble", "Bass", "modules: Sine"},
            {"Poly Pad", "Pad", "modules: Oscillator, Reverb"}};
    };
    chips.sources.favouriteSounds = [] {
        return std::vector<AIChatComponent::SelectionChips::SoundChoice>{{"kick_09.wav", "one-shot, 0.4 s, Drums"},
                                                                         {"loop.wav", "loop, 4.0 s, Keys"}};
    };
}

} // namespace

TEST_F(AIChatComponentTest, PresetsSamplesAndTheProjectAreAddedInOrderNoneTwiceAndCappedAtEight) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AddRig rig;
    auto& chips = rig.chips();
    EXPECT_TRUE(chips.addWholeProject());
    EXPECT_TRUE(chips.addSample("kick_09.wav", "one-shot, 0.4 s, Drums"));
    EXPECT_TRUE(chips.addPreset("Night Bass", "modules: Saw, Filter"));
    EXPECT_TRUE(chips.addPreset("Poly Pad", "modules: Oscillator"));
    EXPECT_FALSE(chips.addPreset("Night Bass", "modules: Saw, Filter")) << "the same preset twice does nothing";
    EXPECT_FALSE(chips.addSample("kick_09.wav", "")) << "nor the same sample";
    EXPECT_FALSE(chips.addWholeProject()) << "the project at most once";
    EXPECT_FALSE(chips.addPreset("  ")) << "no name, no chip";
    EXPECT_EQ(chips.addedTexts(), "Preset: Night Bass|Preset: Poly Pad|Sample: kick_09.wav|Whole project")
        << "presets, then samples, then the project, each in the order added";
    EXPECT_EQ(chips.chipTexts(), "Preset: Night Bass | Preset: Poly Pad | Sample: kick_09.wav | Whole project");
    EXPECT_TRUE(chips.chipRow->chip(0).getTooltip().contains("Added preset: Night Bass (modules: Saw, Filter)"));
    for (int i = 0; i < 4; ++i)
        chips.addSample("s" + juce::String(i) + ".wav");
    EXPECT_EQ(chips.chipRow->count(), 8);
    EXPECT_FALSE(chips.addSample("one-too-many.wav")) << "eight added parts at most";
    EXPECT_EQ(chips.chipRow->count(), 8);
}

TEST_F(AIChatComponentTest, TheXRemovesAnAddedChipWhateverElseTheRowHoldsAndThePollKeepsTheRest) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AddRig rig;
    sc::add(rig.selected, sc::cardsPart({"Filter"}));
    rig.chips().poll();
    rig.chat->askAboutSelection(sc::pinnedPart("Cutoff on Filter"));
    rig.chips().addPoint(1, "Bass");
    rig.chips().addPreset("Night Bass", "d");
    rig.chips().addSample("kick.wav");
    ASSERT_EQ(rig.chips().chipRow->count(), 5) << "selection, pin, point, preset, sample";
    for (int i = 0; i < 3; ++i)
        rig.chips().poll();
    EXPECT_EQ(rig.chips().addedTexts(), "Preset: Night Bass|Sample: kick.wav") << "the 5 Hz read does not drop them";

    rig.chips().chipRow->removeButton(3).onClick();
    EXPECT_EQ(rig.chips().addedTexts(), "Sample: kick.wav");
    EXPECT_EQ(rig.chips().pointCount(), 1) << "the point stays";
    EXPECT_EQ(rig.chips().chipRow->count(), 4);
    EXPECT_EQ(rig.chips().chipRow->texts(), "Selected: Filter | About: Cutoff on Filter | Bass | Sample: kick.wav");
    rig.chips().chipRow->removeButton(3).onClick();
    EXPECT_EQ(rig.chips().addedTexts(), "");
    rig.chips().poll();
    EXPECT_EQ(rig.chips().chipRow->count(), 3);
}

TEST_F(AIChatComponentTest, SendTakesTheAddedChipsAndPutsTheirLinesInTheModelText) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AddRig rig;
    rig.chips().addPreset("Night Bass", "modules: Saw, Filter");
    rig.chips().addSample("kick_09.wav", "one-shot, 0.4 s, Drums");
    rig.chips().addWholeProject();
    rig.typeAndSend("make them fit together");
    ASSERT_FALSE(rig.replies->prompts.isEmpty());
    EXPECT_TRUE(rig.replies->prompts.strings.getLast().endsWith(
        "[Selected in the project]\nPreset: Night Bass -- modules: Saw, Filter\n"
        "Sample: kick_09.wav -- one-shot, 0.4 s, Drums\nProject: the whole project\n[End selection]\n"
        "make them fit together"))
        << rig.replies->prompts.strings.getLast();
    EXPECT_EQ(rig.chips().addedTexts(), "") << "Send takes them";
    EXPECT_EQ(rig.chips().chipRow->count(), 0);

    const auto& message = rig.chat->wordRepliesForTesting().messagesForTesting()[0];
    EXPECT_EQ(message.text, "make them fit together");
    ASSERT_NE(message.selection, nullptr);
    EXPECT_EQ(message.selection->parts.size(), 3u);

    // Try again puts back what the message carried, though the chips are gone.
    rig.chips().arm(message.selection);
    rig.chips().beginRequest();
    EXPECT_TRUE(rig.chips().wrap("again").contains("Preset: Night Bass -- modules: Saw, Filter\n"));
    EXPECT_TRUE(rig.chips().carriesProject());
}

TEST_F(AIChatComponentTest, TheWholeProjectMakesAQuestionAnEditRequestOnALocalModel) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    {
        AddRig rig(/*hosted=*/false);
        rig.typeAndSend("why is it so slow?");
        EXPECT_FALSE(rig.replies->lastSchema.isObject()) << "a question stays a free-text chat";
    }
    AddRig rig(/*hosted=*/false);
    rig.chips().addWholeProject();
    rig.typeAndSend("why is it so slow?");
    EXPECT_TRUE(rig.replies->lastSchema.isObject()) << "with the project it goes the edit way: the combined schema";
    EXPECT_EQ(rig.replies->capabilityCalls, 0);
}

TEST_F(AIChatComponentTest, ThePlusMenuHasSevenItemsAndTheTooltipNamesThem) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AddRig rig;
    EXPECT_EQ(labelsOf(rig.chips().addContext->buildMenu()),
              juce::StringArray({"Selection", "Point at something", "Track or clip", "Preset", "Sound or sample",
                                 "Earlier AI card", "Whole project"}));
    for (const auto* label : {"Track or clip", "Preset", "Sound or sample", "Earlier AI card"})
        EXPECT_NE(itemOf(rig.chips().addContext->buildMenu(), label).subMenu, nullptr) << label;
    const auto tip = rig.chips().addContext->getTooltip();
    EXPECT_TRUE(tip.startsWith("Add context: the selection, Point (")) << tip;
    EXPECT_TRUE(tip.endsWith("a track or clip, a preset, a sound, an earlier AI card or the whole project")) << tip;
    itemOf(rig.chips().addContext->buildMenu(), "Whole project").action();
    EXPECT_EQ(rig.chips().addedTexts(), "Whole project");
}

TEST_F(AIChatComponentTest, EmptySubmenusShowOneDisabledLineSayingWhy) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AddRig rig;
    synth::namelinks::setHooks({});
    const std::vector<std::pair<const char*, const char*>> expected{
        {"Track or clip", "No tracks or clips yet"},
        {"Preset", "No presets"},
        {"Earlier AI card", "No AI cards in this chat yet"}};
    for (const auto& [parent, why] : expected) {
        const auto menu = submenuAt(rig.chips(), {parent});
        ASSERT_EQ(labelsOf(menu), juce::StringArray({why})) << parent;
        EXPECT_FALSE(itemOf(menu, why).isEnabled) << parent;
    }
    const auto sounds = submenuAt(rig.chips(), {"Sound or sample"});
    EXPECT_EQ(labelsOf(sounds), juce::StringArray({"No favourite sounds yet", "Browse sounds..."}));
    EXPECT_FALSE(itemOf(sounds, "No favourite sounds yet").isEnabled);
    EXPECT_FALSE(itemOf(sounds, "Browse sounds...").isEnabled) << "nothing to open without the app";
}

TEST_F(AIChatComponentTest, PresetsGroupedByCategoryAndSoundsFromTheAppAddChipsWithTheirDetails) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AddRig rig;
    wireSources(rig.chips());
    int opened = 0;
    rig.chips().sources.openSoundBrowser = [&] { ++opened; };

    EXPECT_EQ(labelsOf(submenuAt(rig.chips(), {"Preset"})), juce::StringArray({"Bass", "Pad"})) << "by category";
    EXPECT_EQ(labelsOf(submenuAt(rig.chips(), {"Preset", "Bass"})), juce::StringArray({"Night Bass", "Sub Wobble"}));
    pick(rig.chips(), {"Preset", "Pad"}, "Poly Pad");
    EXPECT_EQ(rig.chips().addedTexts(), "Preset: Poly Pad");
    EXPECT_TRUE(rig.chips().chipRow->chip(0).getTooltip().contains("(modules: Oscillator, Reverb)"));
    EXPECT_TRUE(rig.chat->getInputFieldForTesting().hasKeyboardFocus(true) ||
                rig.chat->getInputFocusRequestsForTesting() > 0)
        << "the keys go to the request field";

    EXPECT_EQ(labelsOf(submenuAt(rig.chips(), {"Sound or sample"})),
              juce::StringArray({"kick_09.wav", "loop.wav", "Browse sounds..."}));
    pick(rig.chips(), {"Sound or sample"}, "kick_09.wav");
    EXPECT_EQ(rig.chips().addedTexts(), "Preset: Poly Pad|Sample: kick_09.wav");
    pick(rig.chips(), {"Sound or sample"}, "Browse sounds...");
    EXPECT_EQ(opened, 1);
    EXPECT_EQ(rig.chips().addedTexts(), "Preset: Poly Pad|Sample: kick_09.wav") << "browsing adds nothing";
}

TEST_F(AIChatComponentTest, ATrackOrClipPickedFromTheMenuJoinsTheAboutChip) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AddRig rig;
    using synth::namelinks::PartKind;
    synth::namelinks::Hooks hooks;
    hooks.parts = [] {
        return std::vector<synth::namelinks::PartRef>{{PartKind::card, "1", "Filter"},
                                                      {PartKind::track, "2", "Bass"},
                                                      {PartKind::clip, "3", "Hook"},
                                                      {PartKind::track, "4", "Lead"}};
    };
    synth::namelinks::setHooks(std::move(hooks));
    struct Reset {
        ~Reset() { synth::namelinks::setHooks({}); }
    } reset;
    EXPECT_EQ(labelsOf(submenuAt(rig.chips(), {"Track or clip"})), juce::StringArray({"Bass", "Lead", "Hook"}))
        << "tracks, then clips; no cards";
    pick(rig.chips(), {"Track or clip"}, "Bass");
    pick(rig.chips(), {"Track or clip"}, "Hook");
    EXPECT_EQ(rig.chips().chipTexts(), "About: Bass, Hook");
}

TEST_F(AIChatComponentTest, AnEarlierAICardPickedFromTheMenuBecomesTheCardQuote) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AddRig rig;
    rig.replies->answer = kOscillatorPlan;
    rig.send("add an oscillator");
    rig.send("add an oscillator again");
    auto& reply = rig.chat->cardReplyForTesting();
    const auto cards = labelsOf(submenuAt(rig.chips(), {"Earlier AI card"}));
    ASSERT_GE(cards.size(), 2) << cards.joinIntoString("|");
    EXPECT_EQ(reply.quoted(), 0);

    // The first card of the list is the newest; the second is the older one, which a Reply on it would quote.
    std::int64_t newest = 0, older = 0;
    for (size_t i = 0; i < rig.chat->getMessageCountForTesting(); ++i)
        if (synth::AIChatComponent::CardReply::isTarget(rig.chat->wordRepliesForTesting().messagesForTesting()[i]))
            (older == 0 && newest == 0 ? older : newest) = reply.idAt(i);
    ASSERT_NE(older, 0);
    ASSERT_NE(newest, 0);

    const auto cardMenu = submenuAt(rig.chips(), {"Earlier AI card"});
    juce::PopupMenu::MenuItemIterator it(cardMenu);
    ASSERT_TRUE(it.next());
    it.getItem().action();
    EXPECT_EQ(reply.quoted(), newest) << "newest first";
    it.next();
    it.getItem().action();
    EXPECT_EQ(reply.quoted(), older) << "a second pick replaces the quote";
    EXPECT_FALSE(reply.quoteText().isEmpty());

    rig.typeAndSend("tweak that one");
    EXPECT_EQ(reply.anchorId(), older) << "the request is asked on top of the picked card";
}
