#pragma once

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <vector>

// The light a struck drum leaves behind, shared by the Drum Kit card's pads and the drum machine's row names: how long
// it lasts, how it is painted and the watcher that turns the module's hit counters into it.
// docs/modules/drum-kit.md#hit-light.
namespace synth::ui {

/** How a hit's light lives now: full at once, held for `holdMs`, then faded out over `fadeMs`. */
struct HitLightTiming {
    double holdMs = 0.0;
    double fadeMs = 200.0;
    /** The timing the Animations setting and Reduce Motion ask for. */
    static HitLightTiming forMotion();
};

/** One item's light. */
class HitLevel {
public:
    /** Lights at once; a hit while still lit keeps the brighter of the two. */
    void strike(float velocity, double nowMs);
    /** The brightness at `nowMs`, 0 to 1. */
    float at(double nowMs) const noexcept;
    void clear() noexcept { peak_ = 0.0f; }

private:
    float peak_ = 0.0f;
    double startMs_ = 0.0;
    double scale_ = 1.0;
    HitLightTiming timing_;
};

/** `base` lit with `light`: as far toward `light` as `level` asks while every colour in `texts` stays readable. */
juce::Colour hitLightFill(juce::Colour base, juce::Colour light, std::initializer_list<juce::Colour> texts,
                          float level);
/** Fills the rounded `shape` with the lit colour and rims it in `light`; nothing at level 0. */
void paintHitLight(juce::Graphics& g, juce::Rectangle<float> shape, float corner, juce::Colour base, juce::Colour light,
                   std::initializer_list<juce::Colour> texts, float level);

/** Watches a set of hit words (DrumPadHits.h) once per display frame while `host` is showing and lights the keys that
 *  were struck, unless playbackFlashes() is off (PlaybackFlash.h): the words are still taken as seen then, so turning
 *  it on lights no old hit. Costs no repaint while nothing is lit. */
class HitLights {
public:
    using Emit = std::function<void(int key, std::uint32_t word)>;

    /** `host` must outlive this. */
    explicit HitLights(juce::Component& host);

    /** Reports every key's hit word now. */
    std::function<void(const Emit&)> read;
    /** A key's light changed: repaint what draws it. */
    std::function<void(int key)> onChanged;

    /** Takes the words as they are now as already seen and puts every light out. */
    void rebaseline();
    /** Lights `key` now, without waiting for the sound (a click). */
    void strike(int key, float velocity);
    float level(int key) const;
    /** The keys lit now, ascending. */
    std::vector<int> litKeys() const;
    /** One frame: reads the words and moves the lights. */
    void poll();

    /** Test seams: a clock to step by hand, and watching a host that is not on screen. */
    static void setClockForTest(std::function<double()> clock);
    static void setPollOffScreenForTest(bool poll);

private:
    struct Entry {
        std::uint32_t word = 0;
        bool seen = false;
        bool fromPlayback = false; // lit by the counters, so the flash switch puts it out
        HitLevel light;
        int drawn = 0; // the level last reported, in steps
    };

    bool watching() const;
    void report(int key, Entry& entry, double nowMs);

    juce::Component& host_;
    std::map<int, Entry> entries_;
    double lastPollMs_ = 0.0;
    std::unique_ptr<juce::VBlankAttachment> frames_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HitLights)
};

} // namespace synth::ui
