#pragma once

// SnapshotKnobDisplay.h -- what a card's controls show while snapshots drive their parameters. The blend writes the
// live values from the audio thread without telling anyone, so one writer moves the controls: it leaves a held one
// alone, glides a released one back after the engine's own wait, and glides them all when the ring is moved by hand.
// Message thread only. See docs/modules/snapshots.md.
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

class MotionFramePump;

/** One of the card's own controls that snapshots may drive. */
struct SnapshotControl {
    juce::Component* component = nullptr; // a slider, a combo box, a row of segments or a toggle
    juce::AudioProcessorParameter* param = nullptr;
    juce::String paramId;
    /** A plugin's parameter: it has no range, so the control's own scale is the value's, 0..1. */
    bool hosted = false;
    juce::AudioProcessorGraph::NodeID node; // the module the parameter belongs to
};

class SnapshotKnobDisplay {
public:
    using Control = SnapshotControl;
    struct Host {
        std::function<std::vector<Control>()> controls;
        /** What an automation lane is writing to the control's parameter right now, or nullopt: it wins over the
         *  snapshots. */
        std::function<std::optional<float>(const Control& control)> laneValue;
        /** A control with nothing between two choices changed: the card's layout may depend on it. */
        std::function<void()> steppedChanged;
        std::function<double()> nowMs; // unset: the system clock
    };
    static constexpr double kRingGlideMs = 160.0;

    /** `frames` is the card: its display's frames drive a running glide. */
    SnapshotKnobDisplay(juce::Component& frames, Host host);
    ~SnapshotKnobDisplay();

    /** Brings every driven control to what it should show now; call on the card's tick and when the ring moves.
     *  Repeating it changes nothing. Returns whether a control moved. */
    bool step();
    /** The controls are about to be destroyed: what they showed is forgotten, so one built at the same address is new.
     */
    void forgetControls() { items_.clear(); }
    /** True while a glide or a wait after a release runs. */
    bool isMoving() const noexcept;
    /** A module's or a macro's snapshots (or a lane over them) drive `param`, so nothing else may write its control. */
    static bool drives(const juce::AudioProcessorParameter& param);
    MotionFramePump& getPump() noexcept { return *pump_; }

private:
    struct Item {
        Control control;
        double written = 0.0; // read back after the last write; another value there means someone else wrote it
        double drawn = 0.0;
        double from = 0.0;
        double target = 0.0;
        double startMs = 0.0;
        double delayMs = 0.0;
        double durationMs = 0.0;
        bool moving = false;
        bool afterHand = false; // the running glide is a hand letting go: a target that moves under it keeps its time
        bool held = false;
        bool live = false; // still among the controls (scratch of step())
    };
    Item* itemFor(const Control& control);
    bool follow(Item& item, double now);
    void start(Item& item, double target, double now, double delayMs, double durationMs);
    bool advance(Item& item, double now);
    bool write(Item& item, double norm);
    double now() const;

    Host host_;
    std::vector<Item> items_;
    bool started_ = false;
    bool stepped_ = false;
    std::unique_ptr<MotionFramePump> pump_;
};

} // namespace synth::ui
