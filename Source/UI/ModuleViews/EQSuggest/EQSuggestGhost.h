// EQSuggestGhost.h -- the suggestion on the EQ window's plot: a dashed curve and hollow dots that grow out of the
// user's curve. It eases everything it draws. docs/layout/visualizers.md#suggesting-bands.
#pragma once

#include "Modules/FX/ParametricEQ/ParametricEQSuggestedBand.h"
#include "UI/Theme/Theme.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

class EQSuggestGhost {
public:
    static constexpr double kEaseMs = 160.0;

    struct Band {
        synth::eq::EqSuggestedBand band;
        int slot = -1; // no room for it: it is leaving, or gone
    };
    /** The user's curve in dB at a frequency. */
    using Curve = std::function<float(float hz)>;

    /** Shows `bands` over the user's curve, new ones growing out of it. */
    void show(const std::vector<Band>& bands);
    /** Shrinks back into the curve. */
    void leave();
    /** The bands are the user's own now: it stands still over the old curve, `before`, and fades while its dots go to
     *  where the real ones are. */
    void land(Curve before);
    /** `amount` is eased to, unless `atOnce` (a drag). */
    void setAmount(float amount, bool atOnce);
    /** Dimmed while Before plays. */
    void setHeard(bool heard) { heardTarget_ = heard ? 1.0f : 0.0f; }

    /** Moves the picture on; true when it changed. Without `animate` it only fades, over 80 ms (0 when `plain`). */
    bool step(double dtMs, bool animate, bool plain);
    bool isEmpty() const noexcept { return dots_.empty(); }
    /** Nothing left to ease. */
    bool isSettled() const;
    /** How much of it is there, 0 to 1. */
    float presence() const noexcept;

    /** In the plot's own coordinates, `w` x `h`. */
    void paint(juce::Graphics& g, float w, float h, const Curve& users, const synth::theme::Colors& colors,
               float dotScale) const;
    /** The dots' centres in the same coordinates. */
    std::vector<juce::Point<float>> dotCentres(float w, float h, const Curve& users) const;

private:
    struct Dot {
        synth::eq::EqSuggestedBand band;
        int slot = -1;
        float share = 0.0f; // of its gain, eased, so a band without room sinks away on its own
        float shareTarget = 1.0f;
    };
    float addedDb(float hz) const;
    float grown() const;
    juce::Point<float> centreOf(const Dot& dot, float w, float h, const Curve& users) const;

    std::vector<Dot> dots_;
    float shape_ = 0.0f, alpha_ = 0.0f, landed_ = 0.0f, amount_ = 1.0f, heard_ = 1.0f;
    float target_ = 0.0f, amountTarget_ = 1.0f, heardTarget_ = 1.0f;
    bool landing_ = false;
    Curve before_;
};

} // namespace synth::ui
