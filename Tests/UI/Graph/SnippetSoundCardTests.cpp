// Concern: what a dropped snippet's cards show for a sound that did not come along, and the Save window's
// "Include recordings" switch.
#include "../../Project/SnippetManager/SnippetSoundsTestHelpers.h"
#include "../../TestWait.h"
#include "../Layout/NativeWindowTestGuard.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "UI/Chrome/SaveSnippetDialog.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/MissingSoundNotice.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerChrome.h"
#include "UI/ModuleViews/WavetableDisplayComponent.h"
#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"
#include "UserSettings.h"

namespace {

using synth::SnippetManager;
using synth::SnippetSounds;
using synth::ui::MissingSoundNotice;
using namespace snippet_sounds_test;

class SnippetSoundCardTest : public SoundsHome {
protected:
    void SetUp() override {
        SoundsHome::SetUp();
        library = SnippetManager::getDefaultSnippetsDirectory(); // where a drop looks for the recordings
        editor.setSize(1200, 900);
        editor.onStatusMessage = [this](const juce::String& text) { status = text; };
        editor.drumKit.findInSounds = [this](const juce::String& text) { searched = text; };
    }

    template <typename Module>
    juce::var leftOutSnippet(const std::function<void(Module&)>& load) {
        juce::AudioProcessorGraph graph;
        added.clear();
        load(add<Module>(graph));
        auto snippet = extract(graph);
        juce::String error;
        EXPECT_TRUE(SnippetSounds::attach(snippet, graph, library, false, error));
        return snippet;
    }

    template <typename Chrome>
    Chrome* chromeOfDroppedCard() {
        for (auto* card : editor.getModuleComponents())
            if (auto* chrome = dynamic_cast<Chrome*>(card->getInstrumentChrome()))
                return chrome;
        return nullptr;
    }

    AudioEngine engine;
    GraphEditor editor{engine};
    juce::String status, searched;
};

TEST_F(SnippetSoundCardTest, ADroppedSamplerNamesTheFileAndFindSearchesForIt) {
    const auto loop = music.getChildFile("loop.wav");
    ASSERT_TRUE(writeTone(loop));
    const auto snippet = leftOutSnippet<SamplerModule>([&](SamplerModule& s) { s.loadSampleFile(loop); });

    ASSERT_TRUE(editor.insertSnippetAt(snippet, {100, 100}));
    EXPECT_TRUE(status.contains("loop.wav")) << status;
    auto* chrome = chromeOfDroppedCard<synth::ui::SamplerChrome>();
    ASSERT_NE(chrome, nullptr);
    auto* notice = chrome->getMissingNotice();
    ASSERT_NE(notice, nullptr);
    EXPECT_TRUE(notice->isVisible());
    EXPECT_EQ(notice->getText(), "Saved with loop.wav");
    EXPECT_EQ(notice->getBounds(), chrome->getWaveform().getBounds());

    auto& find = notice->getFindButton();
    EXPECT_TRUE(find.getWantsKeyboardFocus());
    EXPECT_TRUE(find.getTitle().contains("loop.wav"));
    EXPECT_TRUE(find.getTooltip().isNotEmpty());
    ASSERT_TRUE(static_cast<juce::Component&>(find).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    ASSERT_TRUE(synth::test::waitUntil([this] { return searched.isNotEmpty(); })); // the click is posted
    EXPECT_EQ(searched, "loop");
}

TEST_F(SnippetSoundCardTest, ADrumKitCardGrowsForItsNoticeAndShrinksWhenThePadIsFilled) {
    const auto kick = music.getChildFile("kick.wav");
    ASSERT_TRUE(writeTone(kick));
    const auto snippet = leftOutSnippet<DrumKitModule>([&](DrumKitModule& k) { k.setPadFile(0, kick); });
    ASSERT_TRUE(editor.insertSnippetAt(snippet, {100, 100}));
    auto* chrome = chromeOfDroppedCard<synth::ui::DrumKitChrome>();
    ASSERT_NE(chrome, nullptr);
    auto* notice = chrome->getMissingNotice();
    ASSERT_NE(notice, nullptr);
    auto* card = editor.getModuleComponents().getLast();
    const int tall = card->getHeight();
    EXPECT_LE(chrome->getDrumMachineButton().getBottom(), notice->getY());
    EXPECT_LE(notice->getBottom(), tall);

    auto* kit = dynamic_cast<DrumKitModule*>(engine.getGraph().getNodeForId(card->getNodeId())->getProcessor());
    ASSERT_TRUE(kit->setPadFile(0, kick));
    chrome->poll();
    EXPECT_FALSE(notice->isNeeded());
    EXPECT_EQ(card->getHeight(), tall - MissingSoundNotice::kHeight);
}

TEST_F(SnippetSoundCardTest, AWavetableCardNamesItsMissingTableOnTheDisplay) {
    const auto table = music.getChildFile("table.wav");
    ASSERT_TRUE(writeTone(table, 2048 * 4));
    // Loading a file from the card also turns Table to "Loaded File", which is what makes the file sound.
    const auto chooseTable = [](juce::AudioProcessor& module, int choice) {
        auto* param = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&module, "table"));
        ASSERT_NE(param, nullptr);
        *param = choice;
    };
    const auto snippet = leftOutSnippet<WavetableOscillatorModule>([&](WavetableOscillatorModule& w) {
        w.loadWavetableFile(table);
        chooseTable(w, WavetableOscillatorModule::kLoadedTableChoice);
    });
    ASSERT_TRUE(editor.insertSnippetAt(snippet, {100, 100}));
    auto* display = editor.getModuleComponents().getLast()->findChildWithID("wavetableDisplay");
    ASSERT_NE(display, nullptr);
    auto* notice = dynamic_cast<MissingSoundNotice*>(display->findChildWithID("missingSoundNotice"));
    ASSERT_NE(notice, nullptr);
    EXPECT_EQ(notice->getText(), "Saved with table.wav");
    EXPECT_EQ(notice->getBounds(), display->getLocalBounds());

    // Picking a built-in table is a replacement: the notice must stop covering its waveform.
    auto* card = editor.getModuleComponents().getLast();
    auto* module =
        dynamic_cast<WavetableOscillatorModule*>(engine.getGraph().getNodeForId(card->getNodeId())->getProcessor());
    ASSERT_NE(module, nullptr);
    auto* wavetable = dynamic_cast<WavetableDisplayComponent*>(display);
    ASSERT_NE(wavetable, nullptr);
    chooseTable(*module, 0);
    wavetable->tick(0.0); // the display's own timer tick, which follows the Table choice
    EXPECT_TRUE(SnippetSounds::stillMissing(*module).empty());
    EXPECT_FALSE(notice->isNeeded());
    EXPECT_FALSE(notice->isVisible());

    chooseTable(*module, WavetableOscillatorModule::kLoadedTableChoice);
    wavetable->tick(100.0);
    EXPECT_EQ(SnippetSounds::stillMissing(*module).size(), 1u);
    EXPECT_TRUE(notice->isVisible());
}

// Picking a kit fills every pad with it, the one whose own file was left out too.
TEST_F(SnippetSoundCardTest, PickingAKitClearsADrumPadsMissingName) {
    const auto kick = music.getChildFile("kick.wav");
    ASSERT_TRUE(writeTone(kick));
    const auto snippet = leftOutSnippet<DrumKitModule>([&](DrumKitModule& k) { k.setPadFile(0, kick); });
    ASSERT_TRUE(editor.insertSnippetAt(snippet, {100, 100}));
    auto* chrome = chromeOfDroppedCard<synth::ui::DrumKitChrome>();
    ASSERT_NE(chrome, nullptr);
    auto* notice = chrome->getMissingNotice();
    ASSERT_NE(notice, nullptr);
    auto* card = editor.getModuleComponents().getLast();
    auto* kit = dynamic_cast<DrumKitModule*>(engine.getGraph().getNodeForId(card->getNodeId())->getProcessor());
    ASSERT_NE(kit, nullptr);

    // Kit pads with no kit loaded still play the synth drums, so the file is as missing as before.
    kit->fillPadsWithKit();
    chrome->poll();
    EXPECT_EQ(SnippetSounds::stillMissing(*kit).size(), 1u);
    EXPECT_TRUE(notice->isNeeded());

    ASSERT_TRUE(kit->loadInstrumentFromPack("testpack", "keys")); // covers every note
    kit->fillPadsWithKit();
    chrome->poll();
    EXPECT_TRUE(SnippetSounds::stillMissing(*kit).empty());
    EXPECT_FALSE(notice->isNeeded());
    EXPECT_FALSE(notice->isVisible());
}

TEST_F(SnippetSoundCardTest, UndoAndRedoOfADropKeepTheMissingName) {
    const auto loop = music.getChildFile("loop.wav");
    ASSERT_TRUE(writeTone(loop));
    const auto snippet = leftOutSnippet<SamplerModule>([&](SamplerModule& s) { s.loadSampleFile(loop); });
    AppUndoManager undo;
    GraphEditor undoable(engine, &undo);
    undo.setGraphEditor(&undoable);
    undoable.setSize(1200, 900);
    ASSERT_TRUE(undoable.insertSnippetAt(snippet, {100, 100}));
    ASSERT_TRUE(undo.undo());
    ASSERT_TRUE(undo.redo());
    undoable.updateComponents();
    synth::ui::SamplerChrome* chrome = nullptr;
    for (auto* card : undoable.getModuleComponents())
        if (auto* found = dynamic_cast<synth::ui::SamplerChrome*>(card->getInstrumentChrome()))
            chrome = found;
    ASSERT_NE(chrome, nullptr);
    ASSERT_NE(chrome->getMissingNotice(), nullptr);
    EXPECT_EQ(chrome->getMissingNotice()->getText(), "Saved with loop.wav");
}

TEST_F(SnippetSoundCardTest, AnAnimatedDrumKitNoticeHasItsRowWhileItIsOnShow) {
    const auto kick = music.getChildFile("kick.wav");
    ASSERT_TRUE(writeTone(kick));
    const auto snippet = leftOutSnippet<DrumKitModule>([&](DrumKitModule& k) { k.setPadFile(0, kick); });
    ASSERT_TRUE(editor.insertSnippetAt(snippet, {100, 100}));
    auto* chrome = chromeOfDroppedCard<synth::ui::DrumKitChrome>();
    ASSERT_NE(chrome, nullptr);
    auto* card = editor.getModuleComponents().getLast();
    auto* kit = dynamic_cast<DrumKitModule*>(engine.getGraph().getNodeForId(card->getNodeId())->getProcessor());
    const int tall = card->getHeight();
    const auto empty = kit->pad(0);

    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    kit->setPadFile(0, kick);
    chrome->poll();
    EXPECT_EQ(card->getHeight(), tall) << "the row stays while the notice fades out";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_EQ(card->getHeight(), tall - MissingSoundNotice::kHeight);

    kit->setPad(0, empty);
    chrome->poll();
    EXPECT_EQ(card->getHeight(), tall) << "the row is back before the notice fades in";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST_F(SnippetSoundCardTest, AnOrdinarySamplerCardHasNoNotice) {
    juce::AudioProcessorGraph graph;
    add<SamplerModule>(graph);
    ASSERT_TRUE(editor.insertSnippetAt(extract(graph), {100, 100}));
    auto* chrome = chromeOfDroppedCard<synth::ui::SamplerChrome>();
    ASSERT_NE(chrome, nullptr);
    EXPECT_EQ(chrome->getMissingNotice(), nullptr);
    EXPECT_TRUE(status.isEmpty());
}

class SaveSnippetWindowTest : public NeedsDisplayTest {};

TEST_F(SaveSnippetWindowTest, TheSwitchShowsOnlyWithRecordingsAndStartsOn) {
    const auto none = synth::ui::buildSaveSnippetWindow(2, "Keys", {});
    EXPECT_EQ(none.includeRecordings, nullptr);
    EXPECT_FALSE(none.wantsRecordings());

    const auto some = synth::ui::buildSaveSnippetWindow(2, "Keys", {3, 12 * 1000 * 1000});
    ASSERT_NE(some.includeRecordings, nullptr);
    auto& toggle = *some.includeRecordings;
    EXPECT_EQ(toggle.getButtonText(), "Include recordings (3 files, 12 MB)");
    EXPECT_TRUE(toggle.getToggleState());
    EXPECT_TRUE(toggle.getName().isEmpty()) << "a name would be drawn as a second label above the switch";
    EXPECT_TRUE((bool)toggle.getProperties()[synth::ui::kSwitchToggleProperty]);
    EXPECT_TRUE(toggle.getWantsKeyboardFocus());
    EXPECT_TRUE(toggle.getTitle().isNotEmpty());
    EXPECT_TRUE(toggle.getTooltip().isNotEmpty());
    EXPECT_EQ(some.window->getTextEditorContents("name"), "Keys");
}

TEST(SaveSnippetLabelTest, SaysHowManyFilesAndHowBig) {
    EXPECT_EQ(synth::ui::includeRecordingsLabel({3, 12 * 1000 * 1000}), "Include recordings (3 files, 12 MB)");
    EXPECT_EQ(synth::ui::includeRecordingsLabel({1, 44144}), "Include recordings (1 file, 44 KB)");
}

TEST_F(SaveSnippetWindowTest, RecordingsOverTheLimitCannotBeSwitchedOnAndSaySo) {
    const auto big = synth::ui::buildSaveSnippetWindow(1, {}, {1, SnippetSounds::kMaxRecordingBytes + 1});
    ASSERT_NE(big.includeRecordings, nullptr);
    EXPECT_FALSE(big.includeRecordings->isEnabled());
    EXPECT_FALSE(big.wantsRecordings());
    EXPECT_TRUE(big.includeRecordings->getButtonText().contains("too large"));
}

} // namespace
