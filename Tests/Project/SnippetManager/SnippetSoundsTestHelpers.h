#pragma once

// A temporary home for the snippet sound tests: a snippet library, the user's own files, and a test sound pack.

#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/Sampler/SoundPackLibrary.h"
#include "Modules/SamplerModule.h"
#include "Modules/WavetableOscillatorModule/WavetableOscillatorModule.h"
#include "SnippetManager.h"
#include "SnippetManager/SnippetSounds.h"
#include <gtest/gtest.h>

namespace snippet_sounds_test {

inline bool writeTone(const juce::File& file, int frames = 4096, float level = 0.5f) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::AudioBuffer<float> buffer(1, frames);
    for (int i = 0; i < frames; ++i)
        buffer.setSample(0, i, level * std::sin((float)i * 0.05f));
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return false;
    const auto writer = format.createWriterFor(
        stream, juce::AudioFormatWriterOptions{}.withSampleRate(44100.0).withNumChannels(1).withBitsPerSample(16));
    if (writer == nullptr)
        return false;
    return writer->writeFromAudioSampleBuffer(buffer, 0, frames);
}

class SoundsHome : public ::testing::Test {
protected:
    void SetUp() override {
        root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                   .getChildFile("snippet-sounds-" + juce::Uuid().toString());
        library = root.getChildFile("library");
        music = root.getChildFile("music");
        ASSERT_TRUE(library.createDirectory().wasOk());
        makePack(root.getChildFile("packs"));
    }

    void TearDown() override {
        synth::sampler::SoundPackLibrary::setRootsForTests(std::nullopt);
        root.deleteRecursively();
    }

    // A pack "testpack" with one instrument "keys" under `packsRoot`, which becomes the only pack root.
    void makePack(const juce::File& packsRoot) {
        const auto pack = packsRoot.getChildFile("testpack");
        ASSERT_TRUE(writeTone(pack.getChildFile("keys/a.wav")));
        pack.getChildFile("keys/keys.sfz")
            .replaceWithText("<region> sample=a.wav lokey=0 hikey=127 "
                             "pitch_keycenter=60\n");
        pack.getChildFile("pack.json")
            .replaceWithText(R"({"id":"testpack","name":"Test","instruments":[)"
                             R"({"id":"keys","name":"Keys","sfz":"keys/keys.sfz"}]})");
        synth::sampler::SoundPackLibrary::setRootsForTests(std::vector<juce::File>{packsRoot});
    }

    template <typename Module>
    Module& add(juce::AudioProcessorGraph& graph) {
        auto node = graph.addNode(std::make_unique<Module>());
        node->properties.set("x", 0);
        node->properties.set("y", 0);
        added.push_back(node->nodeID);
        return *static_cast<Module*>(node->getProcessor());
    }

    juce::var extract(juce::AudioProcessorGraph& graph) {
        return synth::SnippetManager::extractSnippet(graph, added, "Kit and keys");
    }

    // Inserts `snippet` into `graph` and restores its sounds, as a drop does.
    juce::StringArray drop(const juce::var& snippet, juce::AudioProcessorGraph& graph) {
        std::map<int, juce::AudioProcessorGraph::NodeID> copies;
        inserted = synth::SnippetManager::insertSnippet(snippet, graph, {}, false, nullptr, false, &copies);
        return synth::SnippetSounds::restore(snippet, graph, copies, library);
    }

    template <typename Module>
    Module* dropped(juce::AudioProcessorGraph& graph) {
        for (const auto id : inserted)
            if (auto* node = graph.getNodeForId(id))
                if (auto* module = dynamic_cast<Module*>(node->getProcessor()))
                    return module;
        return nullptr;
    }

    static juce::var soundsOfFirstNode(const juce::var& snippet) {
        return snippet.getProperty("nodes", {})[0].getProperty("sounds", {});
    }

    juce::File root, library, music;
    std::vector<juce::AudioProcessorGraph::NodeID> added, inserted;
};

} // namespace snippet_sounds_test
