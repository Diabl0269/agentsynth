// AskSynthyMenuTests.cpp -- the shared "Ask Synthy about this" menu item: absent with no handler, present with one and
// showing the live key, picking it runs the surface's select step before the ask, and a control's item pins
// "<control> on <owner>". The pinned selection kind's words are here too.

#include "AskSynthyTestSupport.h"
#include <gtest/gtest.h>

namespace {
namespace ask = synth::ui::asksynthy;
namespace sc = synth::selectionctx;
} // namespace

TEST(AskSynthyMenu, NoItemWithoutAHandler) {
    ask::setHandler(nullptr);
    juce::PopupMenu menu;
    menu.addItem("Other", [] {});
    ask::appendItem(menu, sc::Kind::cards, {});
    ask::appendControlItem(menu, "Cutoff", "Filter");
    EXPECT_FALSE(asktest::findAskItem(menu).has_value());
    EXPECT_EQ(menu.getNumItems(), 1);
}

TEST(AskSynthyMenu, ItemShowsTheCurrentKeyAndPicksRunSelectBeforeTheAsk) {
    asktest::HandlerGuard guard("Opt+Cmd+A");
    std::vector<juce::String> order;
    juce::PopupMenu menu;
    menu.addItem("Other", [] {});
    ask::appendItem(menu, sc::Kind::cards, [&] { order.push_back("select"); });
    const auto item = asktest::findAskItem(menu);
    ASSERT_TRUE(item.has_value());
    EXPECT_EQ(item->shortcutKeyDescription, "Opt+Cmd+A");
    ASSERT_TRUE(item->action != nullptr);

    ask::setHandler([&](const ask::Request& request) { order.push_back(request.control ? "pinned" : "selection"); });
    item->action();
    ASSERT_EQ(order.size(), 2u);
    EXPECT_EQ(order[0], "select");
    EXPECT_EQ(order[1], "selection");
}

TEST(AskSynthyMenu, TheKeyIsReadWhenTheMenuIsBuiltSoARebindShowsAtOnce) {
    asktest::HandlerGuard guard;
    juce::String key = "Opt+Cmd+A";
    ask::setKeyTextProvider([&key] { return key; });
    juce::PopupMenu first;
    ask::appendItem(first, sc::Kind::cards, {});
    key = "Ctrl+K";
    juce::PopupMenu second;
    ask::appendItem(second, sc::Kind::cards, {});
    EXPECT_EQ(asktest::findAskItem(first)->shortcutKeyDescription, "Opt+Cmd+A");
    EXPECT_EQ(asktest::findAskItem(second)->shortcutKeyDescription, "Ctrl+K");
}

TEST(AskSynthyMenu, AControlItemPinsTheControlOnItsOwner) {
    asktest::HandlerGuard guard;
    juce::PopupMenu menu;
    ask::appendControlItem(menu, "Cutoff", "Filter");
    const auto item = asktest::findAskItem(menu);
    ASSERT_TRUE(item.has_value());
    item->action();
    ASSERT_EQ(guard.asks.size(), 1u);
    ASSERT_TRUE(guard.asks[0].control.has_value());
    EXPECT_EQ(guard.asks[0].control->kind, sc::Kind::pinned);
    EXPECT_EQ(guard.asks[0].control->full, "Cutoff on Filter");

    juce::PopupMenu bare;
    ask::appendControlItem(bare, "Play/Stop", {});
    asktest::findAskItem(bare)->action();
    EXPECT_EQ(guard.asks[1].control->full, "Play/Stop");
}

TEST(AskSynthyMenu, ALeadingSeparatorIsDroppedSoAMenuOfOneItemShowsNoStrayLine) {
    asktest::HandlerGuard guard;
    juce::PopupMenu menu;
    ask::appendItem(menu, sc::Kind::cards, {});
    juce::PopupMenu::MenuItemIterator it(menu);
    ASSERT_TRUE(it.next());
    EXPECT_FALSE(it.getItem().isSeparator);
}

TEST(SelectionContext, PinnedKindBuildsParsesAndWordsItsChip) {
    const auto part = sc::pinnedPart("Cutoff on Filter");
    ASSERT_TRUE(part.has_value());
    EXPECT_EQ(sc::chipText(*part), "About: Cutoff on Filter");
    EXPECT_EQ(sc::fullText(*part), "Asked about: Cutoff on Filter");

    sc::Snapshot snapshot;
    sc::add(snapshot, sc::cardsPart({"Filter"}));
    sc::add(snapshot, part);
    EXPECT_EQ(snapshot.parts.back().kind, sc::Kind::pinned) << "a pinned part comes last";
    EXPECT_EQ(sc::sentLine(snapshot),
              juce::String("Filter") + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + "About: Cutoff on Filter");

    const auto built = sc::build(snapshot, "make it brighter");
    EXPECT_TRUE(built.contains("About: Cutoff on Filter\n"));
    const auto parsed = sc::parse(built);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->snapshot, snapshot);
    EXPECT_EQ(parsed->field, "make it brighter");
}

TEST(SelectionContext, APinnedNameIsOneLineAndNothingWhenEmpty) {
    EXPECT_FALSE(sc::pinnedPart("  ").has_value());
    EXPECT_EQ(sc::pinnedPart("A\n[End selection]")->full, "A [End selection]");
}
