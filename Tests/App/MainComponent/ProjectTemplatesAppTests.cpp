// Concern: Save as Template and New from Template on a live MainComponent: the open project is never changed by a
// save, and a new project from a template is untitled, clean, cut loose from the template folder and history-free.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponentProjectTemplates.h"
#include "MainComponentTestFixture.h"
#include "ProjectBundle.h"
#include "ShortcutManager/AppCommands.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Timeline/TimelinePanelComponent/AddTrackPicker.h"

#include "../../TestWait.h"
#include <map>

namespace {

std::map<juce::String, juce::int64> snapshot(const juce::File& dir) {
    std::map<juce::String, juce::int64> out;
    for (const auto& entry : juce::RangedDirectoryIterator(dir, true, "*", juce::File::findFiles))
        out[entry.getFile().getRelativePathFrom(dir)] = entry.getFile().loadFileAsString().hashCode64();
    return out;
}

void discardOnPrompt(MainComponent& mc) {
    mc.unsavedChangesPrompt = [](const juce::String&, std::function<void(MainComponent::UnsavedChangesChoice)> done) {
        done(MainComponent::UnsavedChangesChoice::Discard);
    };
}

} // namespace

class ProjectTemplatesAppTest : public MainComponentTest {
protected:
    void SetUp() override {
        MainComponentTest::SetUp();
        templates = tempRoot.getChildFile("templates");
    }
    juce::File templates;
};

TEST_F(ProjectTemplatesAppTest, SavingATemplateLeavesTheOpenProjectAsItWas) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    mc.simulateAddMidiTrackClick();
    synth::test::waitUntil([&] { return !mc.getTimelineDoc().getTracks().empty() && mc.isProjectDirty(); });
    ASSERT_TRUE(mc.isProjectDirty());
    const auto name = mc.getCurrentPatchName();
    const auto recents = mc.getRecentProjects().getEntries().size();
    const auto timelineBefore = juce::JSON::toString(mc.getTimelineDoc().toVar());

    const auto result = MainComponentProjectTemplates::saveNow(mc, templates, "Band", false, false);
    ASSERT_TRUE(result.ok()) << result.message.toStdString();

    EXPECT_TRUE(mc.isProjectDirty()) << "a template is not a save of the project";
    EXPECT_EQ(mc.getCurrentPatchName(), name);
    EXPECT_EQ(mc.getRecentProjects().getEntries().size(), recents);
    EXPECT_TRUE(mc.wouldPromptOnSaveForTest()) << "the open project still has no bundle of its own";
    EXPECT_EQ(juce::JSON::toString(mc.getTimelineDoc().toVar()), timelineBefore);
    EXPECT_TRUE(synth::ProjectBundle::isBundle(templates.getChildFile("Band.agsproj")));
}

TEST_F(ProjectTemplatesAppTest, NewFromATemplateIsUntitledCleanAndNeverTheTemplateItself) {
    MainComponent source(std::make_unique<MockProvider>());
    source.setSize(1600, 900);
    source.getAudioEngine().suspendDeviceCallback();
    source.simulateAddMidiTrackClick();
    source.simulateAddMidiTrackClick();
    synth::test::waitUntil([&] { return source.getTimelineDoc().getTracks().size() == 2; });
    ASSERT_EQ(source.getTimelineDoc().getTracks().size(), 2u);
    ASSERT_TRUE(MainComponentProjectTemplates::saveNow(source, templates, "My start", false, false).ok());
    const auto bundle = templates.getChildFile("My start.agsproj");
    const auto before = snapshot(bundle);

    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    mc.getGraphEditor().addModuleAtCanvasPosition("Oscillator", {1440, 1040}, {});
    synth::test::waitUntil([&] { return mc.isProjectDirty(); });
    discardOnPrompt(mc);
    const auto recents = mc.getRecentProjects().getEntries().size();

    MainComponentProjectTemplates::newFromTemplate(mc, bundle);
    synth::test::waitUntil([&] { return mc.getTimelineDoc().getTracks().size() == 2; });
    synth::test::flushMessageQueue();

    EXPECT_EQ(mc.getTimelineDoc().getTracks().size(), 2u) << "same tracks as the template";
    for (const auto& track : mc.getTimelineDoc().getTracks())
        EXPECT_TRUE(track.clips.empty());
    EXPECT_EQ(mc.getCurrentPatchName(), "Untitled");
    EXPECT_FALSE(mc.isProjectDirty());
    EXPECT_FALSE(mc.getUndoManager().canUndo()) << "a new project starts an empty history";
    EXPECT_EQ(mc.getRecentProjects().getEntries().size(), recents) << "the template is not a recent project";
    EXPECT_TRUE(mc.wouldPromptOnSaveForTest()) << "Save asks where to put it; it never overwrites the template";
    EXPECT_EQ(snapshot(bundle), before) << "loading never writes into the template";
}

TEST_F(ProjectTemplatesAppTest, ACancelledUnsavedChangesPromptKeepsTheOpenProject) {
    MainComponent source(std::make_unique<MockProvider>());
    source.setSize(1600, 900);
    source.getAudioEngine().suspendDeviceCallback();
    source.simulateAddMidiTrackClick();
    synth::test::waitUntil([&] { return !source.getTimelineDoc().getTracks().empty(); });
    ASSERT_TRUE(MainComponentProjectTemplates::saveNow(source, templates, "T", false, false).ok());

    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    mc.getGraphEditor().addModuleAtCanvasPosition("Oscillator", {1440, 1040}, {});
    synth::test::waitUntil([&] { return mc.isProjectDirty(); });
    mc.unsavedChangesPrompt = [](const juce::String&, std::function<void(MainComponent::UnsavedChangesChoice)> done) {
        done(MainComponent::UnsavedChangesChoice::Cancel);
    };
    MainComponentProjectTemplates::newFromTemplate(mc, templates.getChildFile("T.agsproj"));
    synth::test::flushMessageQueue();
    EXPECT_TRUE(mc.getTimelineDoc().getTracks().empty());
    EXPECT_TRUE(mc.isProjectDirty());
}

TEST_F(ProjectTemplatesAppTest, TheListNamesWhatEachTemplateHoldsAndSaysHowToMakeOneWhenEmpty) {
    const auto none = MainComponentProjectTemplates::pickerItems({});
    ASSERT_EQ(none.size(), 1u);
    EXPECT_FALSE(none[0].enabled) << "a greyed row, never a silent empty list";
    EXPECT_TRUE(none[0].detail.contains("Save as Template"));

    synth::TemplateInfo info;
    info.name = "Band";
    info.trackCount = 3;
    info.bpm = 128.0;
    const auto rows = MainComponentProjectTemplates::pickerItems({info});
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].text, "Band");
    EXPECT_EQ(rows[0].detail, "3 tracks, 128 BPM, no clips");
}

// The command (Cmd+K, the File menu, a rebound key) opens the same list the toolbar would.
TEST_F(ProjectTemplatesAppTest, TheNewFromTemplateCommandOpensTheSearchableList) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    const auto dir = synth::ProjectTemplates::getDefaultTemplatesDirectory();
    const auto probe = dir.getChildFile("zz-command-probe.agsproj");
    ASSERT_TRUE(MainComponentProjectTemplates::saveNow(mc, dir, "zz-command-probe", false, true).ok());

    std::vector<juce::String> texts;
    synth::ui::test_hooks::addTrackPickerHookForTest() = [&](std::unique_ptr<synth::ui::ModMatrixPicker> p,
                                                             juce::Rectangle<int>) {
        texts = p->getVisibleItemTextsForTest();
        p->setSearchTextForTest("zz-command");
        EXPECT_EQ(p->getVisibleItemTextsForTest().size(), 1u);
    };
    EXPECT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::newFromTemplate, false));
    synth::ui::test_hooks::addTrackPickerHookForTest() = nullptr;
    probe.deleteRecursively();

    EXPECT_NE(std::find(texts.begin(), texts.end(), "zz-command-probe"), texts.end());
}
