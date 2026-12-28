#pragma once

// FixLights: how the piano roll's fix buttons light up and how the dashed preview of a fix comes and goes. It knows
// nothing of fixes: the owner says which lights are on and which notes to preview; this keeps the two fades (250 ms in
// and 220 ms out for a light, 120 ms for the dashes; instant under Reduce Motion and Animations Off).
// docs/timeline/clips.md#fix-clip. Message thread only; the owner must outlive it.

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/UIAnimation.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

/** Where one note of the clip would land, or that it would go. */
struct FixGhost {
    double startBeat = 0.0; // of the clip
    double lengthBeats = 1.0;
    int pitch = 60;
    bool goes = false;

    bool operator==(const FixGhost&) const = default;
};

class FixLights {
public:
    enum class Light { Quantise, Key, Functions, Scale };
    static constexpr std::size_t kCount = 4;
    static constexpr double kInMs = 250.0;
    static constexpr double kOutMs = 220.0;
    static constexpr double kGhostMs = 120.0;

    FixLights(juce::Component& owner, std::function<void()> repaintLights, std::function<void()> repaintGhosts);
    ~FixLights();

    /** All lights at once, so those that come together fade together. `delayMs` holds the fade in back (the editor is
     *  still fading in itself). */
    void set(const std::array<bool, kCount>& lit, double delayMs = 0.0);
    /** Out at once, dashes too: another clip, or none. */
    void clear();
    bool isLit(Light light) const noexcept { return lit_[(std::size_t)light]; }
    bool anyLit() const noexcept;
    float amount(Light light) const noexcept { return shown_[(std::size_t)light]; }

    /** The preview to show; empty fades it away. The same notes again change nothing. */
    void showGhosts(std::vector<FixGhost> ghosts);
    const std::vector<FixGhost>& ghosts() const noexcept { return ghosts_; }
    /** Every ghost still drawn, those fading away included, with its opacity. */
    void forEachGhost(const std::function<void(const FixGhost&, float opacity)>& visit) const;

    void forceAnimateForTest(bool force) noexcept { force_ = force; }
    void stepLightsForTest(double ms) { lightDriver_.stepForTest(ms); }
    void stepGhostsForTest(double ms) { ghostDriver_.stepForTest(ms); }

private:
    bool animates() const;

    juce::Component& owner_;
    std::function<void()> repaintLights_, repaintGhosts_;
    std::array<bool, kCount> lit_{};
    std::array<float, kCount> shown_{}, from_{};
    std::vector<FixGhost> ghosts_, leaving_;
    float ghostAlpha_ = 0.0f, leavingAlpha_ = 0.0f, leavingFrom_ = 0.0f;
    bool force_ = false;
    juce::VBlankAnimatorUpdater vblank_;
    AnimationDriver lightDriver_, ghostDriver_;
};

} // namespace synth::ui
