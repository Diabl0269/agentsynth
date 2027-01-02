#pragma once

// MorphMapNotes.h -- the sounding notes on a morph map: one small dot per note with its name ("C3"), drawn by the map
// and never a component, so it takes no click. A note grows in, goes where its voice goes and shrinks out when it ends
// (Reduce Motion fades it). By a snapshot, a shape or the ring the notes stand beside it, fanned out, and cover neither
// it nor its name. See docs/layout/visualizers.md.
#include "Modules/Shapes/MorphNoteDots.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <span>
#include <vector>

namespace synth::theme {
struct Colors;
}

namespace synth::ui {

class MorphMapNotes {
public:
    /** What a note keeps clear of, in the map's pixels. */
    struct Scene {
        juce::Rectangle<float> plot;               ///< notes and names stay inside
        juce::Rectangle<float> travel;             ///< where 0..1 lies
        std::vector<juce::Point<float>> anchors;   ///< the centres of the dots and of the ring
        std::vector<juce::Rectangle<float>> names; ///< the dots' names
    };

    /** A note as it is drawn. */
    struct Drawn {
        int voice = 0;
        int note = -1;
        int shape = -1;
        bool leaving = false;
        juce::Point<float> at;     ///< its voice's place, px
        juce::Point<float> offset; ///< from there to where the dot is drawn
        juce::Point<float> target; ///< the offset it eases to
        float amount = 0.0f;       ///< 0 gone, 1 fully there
        juce::String name;         ///< empty when the voice has no pitch
        float labelWidth = 0.0f;
        int side = 0; ///< which side of its anchor it stands on, kept while that side is free

        juce::Point<float> centre() const { return at + offset; }
        /** The dot with its name. */
        juce::Rectangle<float> bounds() const;
        juce::Rectangle<float> labelBounds() const;
    };

    static constexpr float kDotRadius = 3.5f;
    static constexpr float kLabelHeight = 11.0f;

    /** Whether there is anything to do at all; false while nothing sounds and nothing is leaving. */
    bool isIdle(std::span<const MorphNoteDot> dots) const noexcept;

    /** Takes the voices' places, and moves what is arriving, leaving or making room on to `nowMs`. `animate` false
     *  lands everything. Returns the area to repaint, empty when nothing changed. */
    juce::Rectangle<float> sync(std::span<const MorphNoteDot> dots, const Scene& scene, double nowMs, bool animate);

    /** Something is arriving, leaving or making room, so the next frame differs. */
    bool isMoving() const noexcept;

    /** `colourOf` gives a shape's colour, and the ring's for -1. */
    void paint(juce::Graphics& g, const synth::theme::Colors& colors,
               const std::function<juce::Colour(int shape)>& colourOf) const;

    const std::vector<Drawn>& drawn() const noexcept { return notes_; }

private:
    void takeVoices(std::span<const MorphNoteDot> dots, const Scene& scene);
    void layOut(const Scene& scene);
    void placeCluster(const std::vector<Drawn*>& cluster, std::optional<juce::Point<float>> anchor, const Scene& scene,
                      std::vector<juce::Rectangle<float>>& taken);

    std::vector<Drawn> notes_;
    double lastMs_ = 0.0;
    bool reduced_ = false;
};

} // namespace synth::ui
