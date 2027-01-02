// EqTrackListHost.h -- what the EQ list (AllEqsTrackList) needs from the window's owner. Light on purpose: everything
// that opens an EQ includes it through AllEqsHost.h.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace synth::ui {

struct EqDirectory;

/** What the list asks of its window, by uuid. An edit it asks for may rebuild the graph before it returns. */
class EqTrackListHost {
public:
    virtual ~EqTrackListHost() = default;
    virtual EqDirectory directory() = 0;
    virtual juce::AudioProcessorGraph::Node::Ptr eqNode(const juce::String& eq) = 0;
    /** Empty when no EQ is edited. */
    virtual juce::String editedEq() = 0;
    virtual void editEq(const juce::String& eq) = 0;
    virtual void addEq(const juce::String& strip) = 0;
    virtual void toggleEq(const juce::String& eq) = 0;
};

} // namespace synth::ui
