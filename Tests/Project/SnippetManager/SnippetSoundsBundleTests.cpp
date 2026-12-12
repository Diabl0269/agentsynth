// Concern: a snippet with recordings leaves as one file and is taken back only when everything in it checks out.
#include "SnippetSoundsTestHelpers.h"

namespace {

using synth::SnippetManager;
using synth::SnippetSounds;
using namespace snippet_sounds_test;

class SnippetBundleTest : public SoundsHome {
protected:
    // Saves "Loop" with its recording into the library and exports it; returns the exported file.
    juce::File exportLoop() {
        const auto loop = music.getChildFile("loop.wav");
        EXPECT_TRUE(writeTone(loop));
        juce::AudioProcessorGraph graph;
        EXPECT_TRUE(add<SamplerModule>(graph).loadSampleFile(loop));
        auto snippet = SnippetManager::extractSnippet(graph, added, "Loop");
        juce::String error;
        EXPECT_TRUE(SnippetSounds::attach(snippet, graph, library, true, error));
        EXPECT_TRUE(SnippetManager::saveSnippet(library, "Loop", snippet));
        const auto exported = root.getChildFile("out/Loop.agsnip");
        exported.getParentDirectory().createDirectory();
        EXPECT_TRUE(SnippetManager::exportSnippet(library, "Loop", exported).ok);
        return exported;
    }

    // Rebuilds `bundle` with one more entry, or with `manifest` / the audio replaced.
    juce::File rebuild(const juce::File& bundle, const juce::String& extraName, const juce::String& audioBytes = {},
                       bool dropAudio = false) {
        juce::ZipFile zip(bundle);
        juce::ZipFile::Builder builder;
        for (int i = 0; i < zip.getNumEntries(); ++i) {
            const auto name = zip.getEntry(i)->filename;
            std::unique_ptr<juce::InputStream> in(zip.createStreamForEntry(i));
            juce::MemoryBlock data;
            in->readIntoMemoryBlock(data);
            if (name.startsWith("audio/")) {
                if (dropAudio)
                    continue;
                if (audioBytes.isNotEmpty())
                    data.replaceAll(audioBytes.toRawUTF8(), audioBytes.getNumBytesAsUTF8());
            }
            builder.addEntry(std::make_unique<juce::MemoryInputStream>(data, true), 1, name,
                             juce::Time::getCurrentTime());
        }
        if (extraName.isNotEmpty())
            builder.addEntry(std::make_unique<juce::MemoryInputStream>("x", 1, true), 1, extraName,
                             juce::Time::getCurrentTime());
        const auto out = root.getChildFile("out/bad-" + juce::Uuid().toString() + ".agsnip");
        juce::FileOutputStream stream(out);
        builder.writeToStream(stream, nullptr);
        return out;
    }

    void expectRefused(const juce::File& file, const juce::String& because) {
        const auto fresh = root.getChildFile("fresh-" + juce::Uuid().toString());
        fresh.createDirectory();
        const auto result = SnippetManager::importSnippet(file, fresh);
        EXPECT_FALSE(result.ok) << because;
        EXPECT_TRUE(result.message.contains("Nothing was added.")) << result.message;
        EXPECT_TRUE(fresh.findChildFiles(juce::File::findFilesAndDirectories, true).isEmpty()) << because;
    }
};

TEST_F(SnippetBundleTest, ExportDeleteImportBringsTheRecordingIntoAnEmptyLibrary) {
    const auto exported = exportLoop();
    library.deleteRecursively();
    library.createDirectory();
    music.deleteRecursively();

    const auto result = SnippetManager::importSnippet(exported, library);
    ASSERT_TRUE(result.ok) << result.message;
    juce::AudioProcessorGraph graph;
    EXPECT_TRUE(drop(SnippetManager::loadSnippet(SnippetManager::fileForName(library, result.name)), graph).isEmpty());
    EXPECT_EQ(dropped<SamplerModule>(graph)->getSampleName(), "loop.wav");
    EXPECT_EQ(library.findChildFiles(juce::File::findDirectories, false, ".import-*").size(), 0);
}

TEST_F(SnippetBundleTest, ImportNeverReplacesAnExistingName) {
    const auto exported = exportLoop();
    const auto before = SnippetManager::fileForName(library, "Loop").loadFileAsString();
    const auto result = SnippetManager::importSnippet(exported, library);
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_NE(result.name, "Loop");
    EXPECT_EQ(SnippetManager::fileForName(library, "Loop").loadFileAsString(), before);
}

TEST_F(SnippetBundleTest, DeletingASnippetLeavesTheRecordingsForTheProjectsThatUseThem) {
    exportLoop();
    ASSERT_TRUE(SnippetManager::deleteSnippet(library, "Loop"));
    EXPECT_EQ(library.getChildFile(SnippetSounds::kAudioDirName).findChildFiles(juce::File::findFiles, true).size(), 1);
}

TEST_F(SnippetBundleTest, AnUnexpectedOrClimbingEntryRefusesTheWholeFile) {
    const auto exported = exportLoop();
    expectRefused(rebuild(exported, "../escape.wav"), "a climbing name");
    expectRefused(rebuild(exported, "audio/../../escape.wav"), "a climbing audio name");
    expectRefused(rebuild(exported, "/tmp/escape.wav"), "an absolute name");
    expectRefused(rebuild(exported, "extra.txt"), "an extra file");
    expectRefused(rebuild(exported, {}, {}, true), "a recording that is not there");
    expectRefused(rebuild(exported, {}, "not the same bytes"), "a recording that does not match its hash");
    EXPECT_FALSE(root.getChildFile("escape.wav").exists());
}

TEST_F(SnippetBundleTest, AnOversizedDescriptionRefusesTheFile) {
    juce::ZipFile::Builder builder;
    const auto big = juce::String::repeatedString(" ", (int)SnippetManager::kMaxImportBytes + 1) + "{}";
    builder.addEntry(std::make_unique<juce::MemoryInputStream>(big.toRawUTF8(), big.getNumBytesAsUTF8(), true), 9,
                     "snippet.json", juce::Time::getCurrentTime());
    const auto file = root.getChildFile("big.agsnip");
    {
        juce::FileOutputStream stream(file);
        ASSERT_TRUE(builder.writeToStream(stream, nullptr));
    }
    expectRefused(file, "too large");
}

TEST_F(SnippetBundleTest, APlainFileThatRefersToRecordingsItDoesNotHoldIsRefused) {
    exportLoop();
    const auto plain = root.getChildFile("out/plain.agsnip");
    ASSERT_TRUE(SnippetManager::fileForName(library, "Loop").copyFileTo(plain));
    expectRefused(plain, "recordings not in it");
}

TEST_F(SnippetBundleTest, ASnippetWithoutRecordingsStillExportsByteForByte) {
    juce::AudioProcessorGraph graph;
    add<SamplerModule>(graph);
    auto snippet = SnippetManager::extractSnippet(graph, added, "Empty");
    ASSERT_TRUE(SnippetManager::saveSnippet(library, "Empty", snippet));
    const auto exported = root.getChildFile("empty.agsnip");
    ASSERT_TRUE(SnippetManager::exportSnippet(library, "Empty", exported).ok);
    EXPECT_TRUE(exported.hasIdenticalContentTo(SnippetManager::fileForName(library, "Empty")));
}

} // namespace
