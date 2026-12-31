#pragma once

#include "Timeline/DrumCandidates.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/ModuleViews/DrumSequencer/DrumPassMarks.h"
#include <array>
#include <cstdint>
#include <memory>
#include <optional>

// The controls a drum clip has and a card's pattern keeps on the card itself: Variation and Move in the header, the
// picked drum's Density and Chance beside "for <drum>", and the marks of the hits a pass adds or skips. Held by
// DrumMachineComponent, which places and wires them in DrumMachineClipExtras.cpp.
// docs/timeline/drum-machine.md#density-chance-and-variation.
namespace synth::ui {

/** Why a control is greyed while the grid is empty. */
inline constexpr const char* kAddAHitFirst = "Add a hit first";

struct DrumClipExtras {
    explicit DrumClipExtras(juce::Component& grid);

    std::array<CardStepper*, 3> fields() noexcept { return {&density, &chance, &variation}; }
    std::array<juce::Button*, 2> arrows() noexcept { return {moveLeft.get(), moveRight.get()}; }
    /** True when the header or the lane row had no room for one of them: the More menu holds it. */
    bool someInMenu() const;

    CardStepper density, chance, variation;
    std::unique_ptr<juce::Button> moveLeft, moveRight;
    juce::Rectangle<int> densityCaption, chanceCaption, variationCaption, moveCaption;
    const CardStepper* held = nullptr; ///< the field whose gesture runs: it keeps its own number until the gesture ends
    int drumNameWidth = 0;             ///< the widest "for <drum>" of the rows, so picking a drum moves no field

    DrumPassMarks marks;
    struct MarksKey {
        std::int64_t pass = 0;
        double density = 0.5;
        double variation = 0.0;
        bool operator==(const MarksKey&) const = default;
    };
    std::optional<MarksKey> marksKey;                  ///< what the marks show; none = work them out again
    std::optional<synth::DrumCandidates> clipHits;     ///< made when a control first needs them
    std::pair<synth::ClipId, double> marksGrid{{}, 0}; ///< the clip and step the marks were laid on
};

} // namespace synth::ui
