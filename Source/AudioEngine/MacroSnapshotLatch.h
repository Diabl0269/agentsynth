// MacroSnapshotLatch.h -- macro snapshots in the engine: which modules each macro's map reaches, and the one moment in
// a render pass where the maps' rings are read. See docs/modules/snapshots.md#one-map-for-a-whole-macro.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <vector>

namespace synth {

class ModuleSnapshots;

/** The maps of the graph's macros, outer before inner. Immutable once published. */
struct MacroSnapshotLatch {
    struct Map {
        juce::AudioProcessorGraph::Node::Ptr node; // keeps `snapshots` alive
        ModuleSnapshots* snapshots = nullptr;
    };
    std::vector<Map> maps;

    /** Audio thread, before the graph renders: every member then blends with the same ring, whatever the order or the
        thread it renders on. */
    void play(int numSamples) const noexcept;
};

/** Message thread, after any change of the graph's nodes: ties every macro's map in `graph` to its members, by uuid.
    Safe and cheap to repeat. */
std::unique_ptr<MacroSnapshotLatch> linkMacroSnapshots(juce::AudioProcessorGraph& graph);

} // namespace synth
