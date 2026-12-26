#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>

namespace synth {

class ConnectionIndex;
class ListenTap;

/** The tap of the module at `node`: a channel strip's sound after its fader, pan and mute and before the solo gate, any
 *  other module's finished output. Null when there is no such module. Message thread. */
std::shared_ptr<ListenTap> listenTapOf(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node);

/** Where the sound of one edited module is judged against other channels. */
struct EditedListenPoint {
    std::shared_ptr<ListenTap> tap;          // null when the module is gone
    juce::AudioProcessorGraph::NodeID strip; // the channel it plays into
    bool ownOutput = false;                  // no single channel: the module's own output is heard instead
};

/** The one channel strip the module's sound reaches first, whether it is an insert or a card ahead of the strip. When
 *  it reaches none or several, its own output, which still comes after it. Message thread; look it up again after a
 *  graph change. */
EditedListenPoint findEditedListenPoint(juce::AudioProcessorGraph& graph, const ConnectionIndex& cables,
                                        juce::AudioProcessorGraph::NodeID module);

} // namespace synth
