// EqCompareSource.h -- what the EQ window's Compare asks of the project: which channels there are, and where to listen
// to them. The window knows no graph and no document; the app hands it one of these (EqCompareProjectSource).
#pragma once

#include "AudioEngine/Listening/ChannelListener.h"
#include "Mixer/CompareChannels.h"
#include <juce_events/juce_events.h>
#include <memory>
#include <vector>

class AudioEngine;

namespace synth::ui {

/** Broadcasts a change whenever an answer may have changed: tracks, clips, names, cables. Message thread only. */
class EqCompareSource : public juce::ChangeBroadcaster {
public:
    ~EqCompareSource() override { masterReference.clear(); }

    /** What the EQ whose node uuid is `eq` can be compared with now. */
    virtual synth::CompareChannels channelsFor(const juce::String& eq) = 0;

    struct Taps {
        synth::ListenChannel edited;
        std::vector<synth::ListenChannel> compared; // in the order asked for; a channel that is gone is left out
    };
    virtual Taps tapsFor(const juce::String& eq, const std::vector<juce::String>& strips) = 0;
    /** The EQ's own finished output, ahead of its channel's fader; null when it is gone. */
    virtual std::shared_ptr<synth::ListenTap> outputTapFor(const juce::String& eq) = 0;

    /** The project's tracks; null when there is no project behind this. */
    virtual const synth::TimelineDoc* document() const { return nullptr; }

    /** Running as a plugin: the tracks of the host are out of reach. */
    virtual bool isPlugin() const = 0;
    virtual std::shared_ptr<synth::ListenHub> hub() const = 0;

private:
    friend class juce::WeakReference<EqCompareSource>;
    juce::WeakReference<EqCompareSource>::Master masterReference;
};

/** The open project's. `engine`, `doc` and `macros` must outlive it. */
std::unique_ptr<EqCompareSource> makeEqCompareProjectSource(AudioEngine& engine, synth::TimelineDoc& doc,
                                                            const synth::MacroSet& macros);

} // namespace synth::ui
