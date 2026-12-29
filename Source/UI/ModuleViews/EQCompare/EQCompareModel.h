// EQCompareModel.h -- what the EQ window compares with: the list, the ticks and the newest listened frame. One per
// window, shared by its Compare button, its list and the layer over the plot.
#pragma once

#include "EqCompareSource.h"
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

/** Message thread only. The ticks are view state: they are never saved and make no undo step. A tick belongs to a
 *  channel's uuid, so a deleted channel that an undo brings back is still ticked. */
class EQCompareModel : private juce::ChangeListener {
public:
    enum class Tick { Off, Mixed, On };
    class Listener {
    public:
        virtual ~Listener() = default;
        /** The rows, the ticks or a name changed. */
        virtual void compareChanged() = 0;
    };

    /** `source` may go before this does: the list is then empty and nothing is heard. */
    EQCompareModel(EqCompareSource& source, juce::String eqUuid);
    ~EQCompareModel() override;

    void addListener(Listener* listener) { listeners_.add(listener); }
    void removeListener(Listener* listener) { listeners_.remove(listener); }

    const synth::CompareChannels& channels() const noexcept { return channels_; }
    bool isPlugin() const { return source_ != nullptr && source_->isPlugin(); }
    /** The row of one channel, or null when it is not in the project now. */
    const synth::CompareRow* track(const juce::String& strip) const;

    /** Asks the project again now. The source's own broadcasts arrive a message later, and a strip's mute broadcasts
     *  nothing. */
    void refresh();

    Tick tickOf(const std::vector<juce::String>& strips) const;
    bool isTicked(const juce::String& strip) const;
    /** Uses `ticks` (the order they were made in) from now on, so they outlive this. Also after `ticks` changed. */
    void shareTicks(std::shared_ptr<std::vector<juce::String>> ticks);
    /** Ticks every channel of `strips`, or unticks them all when they were all ticked. */
    void toggle(const std::vector<juce::String>& strips);
    void untick(const std::vector<juce::String>& strips);
    /** The same for the channels that play together with the edited one, asked anew first. */
    void togglePlayingTogether();
    /** The ticked channels that are in the project now, in mixer order. */
    std::vector<juce::String> compared() const;
    /** The same channels in the order they were ticked. */
    std::vector<juce::String> comparedInTickOrder() const;

    /** Whether anyone can see the result. Nothing is listened to while this is false or nothing is ticked. */
    void setActive(bool active);
    bool isListening() const noexcept { return !listening_.empty(); }

    /** True when a new frame has arrived since the last call; frame() is then the new one. */
    bool poll();
    /** The newest frame, kept while a changed set waits for its first; null before the first one. */
    const synth::ListenFrame* frame() const noexcept { return frame_.get(); }
    /** How often the listener was handed a set (the engine blanks its frame each time). */
    int setChangesForTest() const noexcept { return setChanges_; }

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
    void setTicks(const std::vector<juce::String>& strips, bool on);
    void listen();

    juce::WeakReference<EqCompareSource> source_;
    const juce::String eq_;
    synth::CompareChannels channels_;
    std::shared_ptr<std::vector<juce::String>> ticked_ = std::make_shared<std::vector<juce::String>>();
    bool active_ = false;
    synth::ChannelListener listener_;
    std::vector<std::pair<juce::String, std::shared_ptr<synth::ListenTap>>> listening_; // the edited one first
    std::shared_ptr<const synth::ListenFrame> frame_;
    bool lookedForClosed_ = false;
    int setChanges_ = 0;
    juce::ListenerList<Listener> listeners_;
};

} // namespace synth::ui
