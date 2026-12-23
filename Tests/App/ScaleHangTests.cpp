// ScaleHangTests.cpp
//
// The main-thread-stall guard: the work an action does on the message thread, counted at N and at 4N, for the lists and
// ticks whose cost grows with the project (a plugin's parameter count, the number of routings). Counters, never clocks,
// so it holds on a loaded CI machine. The disabled bench at the bottom prints the real times; run it by hand:
//   ./Tests --gtest_also_run_disabled_tests --gtest_filter='ScaleHang.DISABLED_*'

#include "../StubPluginInstance.h"
#include "../UI/Graph/CardBody/CardCanvas.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "StallProbe.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/GraphEditor/GraphEditorPaintMemo.h"
#include "UI/Graph/ModMatrixComponent.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Graph/PluginKnobPicker/HostedModTargetPicker.h"
#include "UI/Layout/LayoutUtil.h"
#include <chrono>
#include <cstdio>
#include <gtest/gtest.h>

using namespace cardbody_test;
using synth::HostedPluginModule;
using synth::test::StubBackend;
using synth::test::StubParamSpec;
using synth::test::StubPluginInstance;

namespace {

double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

template <typename Predicate>
bool pumpUntil(Predicate predicate, int timeoutMs = 5000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (!predicate() && std::chrono::steady_clock::now() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    return predicate();
}

juce::PluginDescription manyParamDescription() {
    juce::PluginDescription description;
    description.name = "Big Plugin";
    description.pluginFormatName = "VST3";
    description.uniqueId = 0xB16;
    description.deprecatedUid = 0xB16;
    description.fileOrIdentifier = "/nonexistent/test/path/BigPlugin.vst3";
    return description;
}

std::vector<StubParamSpec> manyParams(int count) {
    std::vector<StubParamSpec> specs;
    specs.reserve((size_t)count);
    for (int i = 0; i < count; ++i)
        specs.push_back({"p" + juce::String(i), "Param " + juce::String(i), 0.25f});
    return specs;
}

// An LFO and a plugin with `params` parameters on a real canvas.
struct ManyParamCanvas : CardCanvas {
    StubBackend backend;
    NodeID lfoId, pluginId;
    HostedPluginModule* hosted = nullptr;

    explicit ManyParamCanvas(int params) {
        backend.setFactory([params] {
            return std::make_unique<StubPluginInstance>(2, 2, "Big Plugin", 0xB16, "VST3", manyParams(params));
        });
        lfoId = add(std::make_unique<LFOModule>(), 0, 0);
        auto owned = std::make_unique<HostedPluginModule>();
        hosted = owned.get();
        pluginId = add(std::move(owned), 600, 0);
        hosted->loadPlugin(manyParamDescription(), backend);
        EXPECT_TRUE(pumpUntil([this] { return hosted->hasInstance(); }));
        editor.updateComponents();
    }

    juce::Point<int> cardBodyPoint() {
        auto* plugin = card(pluginId);
        return plugin->getPosition() + juce::Point<int>(plugin->getWidth() / 2, ModuleComponent::kHeaderHeight / 2);
    }

    // A cable released on the card's body: the picker it opens, instead of a call-out (none can open headless).
    std::unique_ptr<synth::ui::ModMatrixPicker> dropCableOnBody() {
        std::unique_ptr<synth::ui::ModMatrixPicker> picker;
        synth::ui::test_hooks::hostedModTargetPickerHookForTest() = [&picker](auto p) { picker = std::move(p); };
        editor.beginConnectionDrag(card(lfoId), 0, /*isInput*/ false, /*isMidi*/ false, {0, 0});
        editor.dragConnection(cardBodyPoint());
        editor.endConnectionDrag(cardBodyPoint());
        synth::ui::test_hooks::hostedModTargetPickerHookForTest() = nullptr;
        return picker;
    }
};

// `routings` routings from one LFO, each onto its own Filter's Cutoff, on a real canvas.
struct ManyRoutingCanvas : CardCanvas {
    NodeID lfoId;

    explicit ManyRoutingCanvas(int routings) {
        lfoId = add(std::make_unique<LFOModule>(), 0, 0);
        for (int i = 0; i < routings; ++i) {
            const auto filter = add(std::make_unique<FilterModule>(), 400 + 300 * (i % 8), 300 * (i / 8));
            engine.addModRouting(lfoId, 0, filter, 1);
        }
        editor.updateComponents();
    }
};

} // namespace

namespace {

int nameReads(HostedPluginModule& hosted) {
    int total = 0;
    for (auto* param : hosted.getActiveInstanceForEditor()->getParameters())
        if (auto* stub = dynamic_cast<synth::test::StubHostedParameter*>(param))
            total += stub->nameReads;
    return total;
}

struct PickerOpenWork {
    int modelBuilds = 0;
    int nameReads = 0;
};

// What one more open of the list costs once the plugin's list has been read.
PickerOpenWork workToOpenThePicker(int params) {
    ManyParamCanvas c(params);
    (void)c.hosted->getInstanceParameters();
    auto& counters = graph_editor_paint::workCounters();
    counters = {};
    const int readsBefore = nameReads(*c.hosted);
    auto picker = c.dropCableOnBody();
    EXPECT_NE(picker, nullptr);
    if (picker != nullptr)
        EXPECT_EQ((int)picker->getVisibleItemTextsForTest().size(), params);
    return {counters.cardLayoutModelBuilds, nameReads(*c.hosted) - readsBefore};
}

} // namespace

// Regression test for FRO1157: a cable dropped on a big plugin's card froze the app, because the list read the whole
// card layout again for every parameter.
TEST(ScaleHang, OpeningTheParameterListReadsTheCardLayoutOnceHoweverBigThePlugin) {
    const auto at750 = workToOpenThePicker(750);
    const auto at3000 = workToOpenThePicker(3000);
    EXPECT_EQ(at750.modelBuilds, 1);
    EXPECT_EQ(at3000.modelBuilds, 1);
}

// The card's own knobs read their labels, a handful however many parameters the plugin lists.
TEST(ScaleHang, OpeningTheParameterListAsksThePluginForNoNameItAlreadyKnows) {
    const int at750 = workToOpenThePicker(750).nameReads;
    EXPECT_EQ(workToOpenThePicker(3000).nameReads, at750);
    EXPECT_LE(at750, 16);
}

TEST(ScaleHang, ThePluginsParameterNamesAreReadOnceAndAgainOnlyWhenItSaysTheyChanged) {
    ManyParamCanvas c(50);
    (void)c.hosted->getInstanceParameters();
    const int settled = nameReads(*c.hosted);
    (void)c.hosted->getInstanceParameters();
    EXPECT_EQ(nameReads(*c.hosted), settled);

    auto* instance = c.hosted->getActiveInstanceForEditor();
    dynamic_cast<synth::test::StubHostedParameter*>(instance->getParameters()[3])->setNameForTest("Renamed");
    EXPECT_EQ(c.hosted->getInstanceParameters()[3].displayName, "Param 3") << "no notice yet, the list is kept";
    instance->updateHostDisplay(juce::AudioProcessor::ChangeDetails().withParameterInfoChanged(true));
    EXPECT_EQ(c.hosted->getInstanceParameters()[3].displayName, "Renamed");
}

TEST(ScaleHang, APickFromTheParameterListCostsAFixedNumberOfLayoutReads) {
    const auto work = [](int params) {
        ManyParamCanvas c(params);
        auto picker = c.dropCableOnBody();
        auto& counters = graph_editor_paint::workCounters();
        counters = {};
        picker->setSearchTextForTest("param " + juce::String(params - 1));
        picker->chooseVisibleItemForTest(0);
        EXPECT_GE(c.hosted->modChannelForParam("p" + juce::String(params - 1)), 0);
        return counters.cardLayoutModelBuilds;
    };
    EXPECT_EQ(work(750), work(3000));
}

// One tick of the open matrix reads the cables once and refreshes each row once, however many routings there are.
TEST(ScaleHang, AMatrixTickIndexesTheCablesOnceAndRefreshesEachRowOnce) {
    int scans[2]{};
    const int sizes[2]{10, 40};
    for (int i = 0; i < 2; ++i) {
        ManyRoutingCanvas c(sizes[i]);
        auto& matrix = c.editor.getModMatrix();
        matrix.updateRowsFromGraph();
        auto& counters = graph_editor_paint::workCounters();
        counters = {};
        matrix.updateRowsFromGraph();
        scans[i] = counters.cableScans;
        EXPECT_EQ(counters.modRowRefreshes, sizes[i]);
    }
    EXPECT_EQ(scans[0], scans[1]);
    EXPECT_LE(scans[1], 1);
}

// A cable rebuild (every drag tick across a macro border, every undo) asks each card where each of its cable ends
// lands; each answer used to read the module's whole modulation-target list again, so the rebuild grew with cards x
// jacks x cables. Inside the rebuild's JackLayoutPass a card reads its list once.
TEST(ScaleHang, ACableRebuildReadsEachCardsModulationTargetsOnce) {
    int reads[2]{};
    const int sizes[2]{10, 40};
    for (int i = 0; i < 2; ++i) {
        ManyRoutingCanvas c(sizes[i]);
        c.editor.notifyModuleContentChanged(); // drops the cable memo, so the next build is a full rebuild
        auto& counters = graph_editor_paint::workCounters();
        counters = {};
        const int rebuildsBefore = c.editor.getCableRebuildCountForTest();
        EXPECT_EQ(c.editor.getVisibleCableCount(), sizes[i]);
        EXPECT_EQ(c.editor.getCableRebuildCountForTest(), rebuildsBefore + 1);
        reads[i] = counters.modTargetReads;
        EXPECT_LE(reads[i], sizes[i] + 1) << "one read per card: " << sizes[i] << " Filters and the LFO";
    }
    EXPECT_LE(reads[1], 4 * reads[0] + 4);
}

// A card repainted for one moving knob, ring or LED while a song plays runs its whole paint() under that clip, and
// placing each drawn jack re-derived the whole jack column, each jack's knob and the module's modulation targets
// (allocating every target's name): jacks x jacks reads per paint, most of the main thread's time while playing.
// Inside the paint's own JackLayoutPass the card reads its targets once, and the pixels are the same.
TEST(ScaleHang, ACardPaintReadsItsModulationTargetsOnce) {
    CardCanvas c;
    const auto filter = c.add(std::make_unique<FilterModule>(), 0, 0);
    c.editor.updateComponents();
    auto* card = c.card(filter);
    ASSERT_NE(card, nullptr);
    ASSERT_GT(card->getWidth(), 0);
    const auto paintCard = [card] {
        juce::Image image(juce::Image::ARGB, card->getWidth(), card->getHeight(), true);
        juce::Graphics g(image);
        card->paint(g);
        return image;
    };
    auto& counters = graph_editor_paint::workCounters();
    counters = {};
    const auto first = paintCard();
    EXPECT_EQ(counters.modTargetReads, 1) << "one read for the whole paint, not one per jack asked about";

    const auto second = [&] {
        const ModuleComponent::JackLayoutPass outer; // a paint inside an open pass joins it and draws the same
        return paintCard();
    }();
    for (int y = 0; y < first.getHeight(); ++y)
        for (int x = 0; x < first.getWidth(); ++x)
            ASSERT_EQ(first.getPixelAt(x, y).getARGB(), second.getPixelAt(x, y).getARGB()) << x << "," << y;

    // The memo answers exactly what the live path answers: every jack sits where it sits outside a pass.
    const int inputs = c.processor(filter)->getTotalNumInputChannels();
    std::vector<juce::Point<int>> live;
    for (int i = 0; i < inputs; ++i)
        live.push_back(card->getPortCenter(i, true));
    const ModuleComponent::JackLayoutPass pass;
    for (int i = 0; i < inputs; ++i)
        EXPECT_EQ(card->getPortCenter(i, true), live[(size_t)i]) << "input " << i;
}

// Regression test for FRO1807: a routing change re-synced the mod dots of every card, and each card with no modulated
// knob still read its modulation targets (cards x targets), so one cable edit on a big canvas cost most of a second.
TEST(ScaleHang, ARoutingChangeReadsTheTargetsOnlyOfTheCardsWithARoutedKnob) {
    CardCanvas c;
    const auto lfo = c.add(std::make_unique<LFOModule>(), 0, 0);
    std::vector<NodeID> filters;
    for (int i = 0; i < 12; ++i)
        filters.push_back(c.add(std::make_unique<FilterModule>(), 400 + 300 * (i % 6), 300 * (i / 6)));
    c.engine.addModRouting(lfo, 0, filters[0], 1);
    c.editor.updateComponents();
    c.editor.timerCallback();
    ASSERT_NE(c.card(filters[0])->getModDotButton(1), nullptr);
    EXPECT_TRUE(c.card(filters[0])->getModDotButton(1)->isVisible());

    c.engine.addModRouting(lfo, 0, filters[1], 1); // the routing set changes
    auto& counters = graph_editor_paint::workCounters();
    counters = {};
    c.editor.timerCallback();
    std::printf("mod dot sync: %d target reads for %d cards (2 routed)\n", counters.modTargetReads,
                (int)c.editor.getModuleComponents().size());
    EXPECT_LE(counters.modTargetReads, 4) << "about one read per card with a routed Cutoff (2), not one per card (13)";
    for (int i = 0; i < 2; ++i) {
        auto* button = c.card(filters[(size_t)i])->getModDotButton(1);
        ASSERT_NE(button, nullptr);
        EXPECT_TRUE(button->isVisible()) << "routed Cutoff " << i << " shows its dot";
    }
}

namespace {
// The box tests to place a card beside a crowded spot on a canvas that holds `farCards` more cards elsewhere.
long long boxTestsToPlaceACard(int farCards) {
    using namespace synth::LayoutUtil;
    std::vector<Box> boxes;
    juce::uint32 id = 2;
    for (int r = 0; r < 3; ++r) // the crowd: a 3 x 3 block of cards over the spot asked for
        for (int c = 0; c < 3; ++c)
            boxes.push_back({NodeID{id++}, {1000 + 300 * c, 1000 + 420 * r, 280, 400}});
    for (int i = 0; i < farCards; ++i) // the rest of the project, rows of cards well away from it
        boxes.push_back({NodeID{id++}, {6000 + 300 * (i % 40), 300 * (i / 40) * 2, 280, 400}});
    freeSlotSearchCountersForTest() = {};
    const auto spot = findFreeSlot({1300, 1420}, 280, 400, boxes, NodeID{1});
    const long long tests = freeSlotSearchCountersForTest().boxTests;
    EXPECT_FALSE(intersectsAny({spot.x, spot.y, 280, 400}, boxes, NodeID{1}, kCollisionGap));
    return tests;
}
} // namespace

// Adding a module finds it a free spot with a spiral search of up to 256 rings; each spot was tested against every
// card on the canvas, so one add on the Load test project spent most of its time there, more the bigger the project.
// The search now tests a spot only against the cards near it, so cards far away cost nothing.
TEST(ScaleHang, PlacingANewCardTestsOnlyTheCardsNearItsSpot) {
    const long long few = boxTestsToPlaceACard(100);
    const long long many = boxTestsToPlaceACard(400);
    EXPECT_GT(few, 0);
    EXPECT_LE(many, few + few / 4) << "few far cards: " << few << ", four times as many: " << many;
}

namespace {
std::vector<synth::ui::ModMatrixPicker::Item> manyPickerItems(int count) {
    std::vector<synth::ui::ModMatrixPicker::Item> items;
    for (int i = 0; i < count; ++i)
        items.push_back({i + 1, "Plugins", "Param " + juce::String(i + 1)});
    return items;
}
constexpr int kMostRowsInAPicker = 40; // what fits in the picker's height at the shortest row, plus the overscan
} // namespace

// A list of thousands makes only the rows in view, and a key press steers only those.
TEST(ScaleHang, APickerOfThousandsMakesOnlyTheRowsInViewAndAKeySteersOnlyThose) {
    synth::ui::ModMatrixPicker picker("destination", manyPickerItems(3000), 0, [](int) {});
    EXPECT_GT(picker.getRowComponentCountForTest(), 0);
    EXPECT_LE(picker.getRowComponentCountForTest(), kMostRowsInAPicker);
    const int steered = picker.getRowsSteeredForTest();
    picker.setSearchTextForTest("param 29");
    EXPECT_EQ(picker.getVisibleItemTextsForTest().size(), 159u); // every number holding "29"
    EXPECT_LE(picker.getRowsSteeredForTest() - steered, 2 * kMostRowsInAPicker);
    EXPECT_LE(picker.getRowComponentCountForTest(), 2 * kMostRowsInAPicker);
}

// Up, Down and Return reach rows that had no component when the list opened.
TEST(ScaleHang, TheKeyboardWalksAPickerOfThousandsPastTheRowsThatExisted) {
    int chosen = 0;
    synth::ui::ModMatrixPicker picker("destination", manyPickerItems(3000), 0, [&](int id) { chosen = id; });
    for (int i = 0; i < 500; ++i) {
        picker.sendKeyForTest(juce::KeyPress(juce::KeyPress::downKey));
        ASSERT_TRUE(picker.isHighlightInViewForTest()) << i;
    }
    EXPECT_EQ(picker.getHighlightedItemIndexForTest(), 500);
    EXPECT_GT(picker.getViewTopForTest(), 0);
    EXPECT_LE(picker.getRowComponentCountForTest(), kMostRowsInAPicker);
    for (int i = 0; i < 100; ++i)
        picker.sendKeyForTest(juce::KeyPress(juce::KeyPress::upKey));
    EXPECT_TRUE(picker.isHighlightInViewForTest());
    picker.sendKeyForTest(juce::KeyPress(juce::KeyPress::returnKey));
    EXPECT_EQ(chosen, 401);
}

// Regression test for FRO874: a filter pass scrolled to the top after the highlight, losing the best match's row.
TEST(ScaleHang, FilteringAScrolledPickerKeepsTheBestMatchInView) {
    synth::ui::ModMatrixPicker picker("destination", manyPickerItems(3000), 0, [](int) {});
    for (int i = 0; i < 300; ++i)
        picker.sendKeyForTest(juce::KeyPress(juce::KeyPress::downKey));
    picker.setSearchTextForTest("param 2999");
    EXPECT_EQ(picker.getVisibleItemTextsForTest().size(), 1u);
    EXPECT_TRUE(picker.isHighlightInViewForTest());
}

TEST(ScaleHang, DISABLED_PrintsWhatEachActionCosts) {
    for (const int params : {750, 3000}) {
        ManyParamCanvas c(params);
        auto t0 = nowMs();
        const auto items = synth::ui::hostedModTargetItems(*c.hosted, c.editor, c.pluginId);
        const double build = nowMs() - t0;
        t0 = nowMs();
        auto picker = c.dropCableOnBody();
        const double drop = nowMs() - t0;
        ASSERT_NE(picker, nullptr);
        double keysWorst = 0;
        for (const auto* query : {"p", "pa", "par", "para", "param", "param ", "param 2", "param 29", ""}) {
            t0 = nowMs();
            picker->setSearchTextForTest(query);
            keysWorst = std::max(keysWorst, nowMs() - t0);
        }
        picker->setSearchTextForTest("param 29");
        t0 = nowMs();
        picker->chooseVisibleItemForTest(0);
        const double pick = nowMs() - t0;
        const double stall = bench::worstStallMs(500);
        std::printf(
            "params=%d items=%zu itemBuild=%.2fms dropToPicker=%.2fms worstKey=%.2fms pick=%.2fms stallAfter=%.2fms\n",
            params, items.size(), build, drop, keysWorst, pick, stall);
    }
    for (const int routings : {10, 40}) {
        ManyRoutingCanvas c(routings);
        auto& matrix = c.editor.getModMatrix();
        auto t0 = nowMs();
        matrix.updateRowsFromGraph();
        const double open = nowMs() - t0;
        ASSERT_EQ(matrix.getNumRowsForTest(), routings);
        t0 = nowMs();
        constexpr int kTicks = 50;
        for (int i = 0; i < kTicks; ++i)
            matrix.updateRowsFromGraph();
        const double tick = (nowMs() - t0) / kTicks;
        std::printf("routings=%d firstFill=%.2fms tick=%.3fms\n", routings, open, tick);
    }
    std::fflush(stdout);
}
