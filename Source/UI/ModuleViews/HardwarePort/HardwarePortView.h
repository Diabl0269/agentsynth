#pragma once

// The Hardware card's "Port" row: the MIDI output its notes leave by, and in words whether it is there
// (docs/control/hardware-midi-out.md#for-the-card). The list is rebuilt each time it opens and whenever the module's
// port or its status changes. A saved port that is missing stays listed and chosen.

#include "Modules/HardwareModule.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

class GraphEditor;

namespace synth {
class CardBody;
}

namespace synth::ui {

class HardwarePortView final
    : public juce::Component
    , private juce::ChangeListener {
public:
    /** What the card gives the view: the ports to list, and the undo record of a choice already made. */
    struct Hooks {
        std::function<std::vector<synth::MidiPortRef>()> ports;
        std::function<void(const juce::var& before, const juce::var& after)> recordEdit;
        bool inPlugin = false; // a plugin build, which has no ports
    };

    explicit HardwarePortView(HardwareModule& module);
    ~HardwarePortView() override;

    void setHooks(Hooks hooks);
    bool hasHooks() const noexcept { return static_cast<bool>(hooks_.ports); }
    /** The module is already freed: never touch it again. */
    void releaseModule() noexcept { module_ = nullptr; }

    /** The label, the combo and the status line under it. */
    static int preferredHeight() noexcept;

    juce::ComboBox& getPortBox() noexcept { return box_; }
    juce::String getStatusText() const { return status_.getText(); }

    void resized() override;
    void lookAndFeelChanged() override;
    void parentHierarchyChanged() override;

private:
    // A combo whose list is read afresh before it opens or is stepped through: a plugged-in port notifies nobody
    // while no port is chosen.
    struct PortBox final : juce::ComboBox {
        std::function<void()> beforeUse;
        void showPopup() override;
        // A long port name is cut with an ellipsis, never squeezed narrow.
        void resized() override;
        void lookAndFeelChanged() override;
        void keepTextWidth();
        bool keyPressed(const juce::KeyPress& key) override;
    };

    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void rebuild();
    void updateStatus();
    void choose();

    HardwareModule* module_;
    Hooks hooks_;
    juce::Label caption_;
    PortBox box_;
    juce::Label status_;
    std::vector<synth::MidiPortRef> entries_; // by item id - 1; the first is "no port"
};

/** Gives the card body's Port row its ports and undo record, once; does nothing for any other card. */
void wireHardwarePortView(synth::CardBody* body, GraphEditor& editor, juce::AudioProcessorGraph::NodeID nodeId);

} // namespace synth::ui
