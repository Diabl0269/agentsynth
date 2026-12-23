#pragma once

#include "Modules/BandMeterSource.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {
bool isScrolledOutOfView(const juce::Component& component); // ScrolledOutOfView.h; not included, this header is wide
}

/** Live per-band gain readout for a multiband card (the Multiband Compressor): one row per band, each a bar in the
 *  gain-reduction meter's style whose centre is 0 dB. The cut fills left of centre in the gain-reduction colour, the
 *  lift fills right of centre in the accent, each up to kMaxDb, with both readings in decibels at the bar's ends.
 *
 *  Keyboard and screen reader: read-only, so not a Tab stop; it carries a title, description and tooltip like
 *  GainReductionMeterComponent. Repaint discipline is that meter's: its own 20 Hz timer, running only while shown,
 *  repaints only when a shown reading (tenths of a dB) changes, and never invalidates the card's cached image.
 */
class BandMeterComponent
    : public juce::Component
    , public juce::SettableTooltipClient
    , public juce::Timer {
public:
    explicit BandMeterComponent(BandMeterSource& sourceToWatch)
        : source(sourceToWatch) {
        setTitle("Band meters");
        setDescription("How far each band (low, mid, high) is turned down and up right now, in decibels");
        setTooltip("Band meters: how far each band is turned down (left) and up (right) right now");
        setInterceptsMouseClicks(false, false);
        startTimerHz(kRefreshHz);
    }

    ~BandMeterComponent() override { stopTimer(); }

    static constexpr int getHeight() noexcept {
        return kCaptionHeight + BandMeterSource::kMaxBands * (kRowHeight + kRowGap);
    }
    static constexpr float getMaxDecibels() noexcept { return kMaxDb; }

    /** Maps a reading in decibels onto [0, 1] of one half of the bar. */
    static float toHalfFraction(float db) noexcept { return juce::jlimit(0.0f, 1.0f, db / kMaxDb); }
    static float quantise(float db) noexcept { return std::round(juce::jmax(0.0f, db) * 10.0f) * 0.1f; }
    static juce::String cutText(float db) {
        const float shown = quantise(db);
        return shown <= 0.0f ? juce::String("0.0") : "-" + juce::String(shown, 1);
    }
    static juce::String liftText(float db) { return "+" + juce::String(quantise(db), 1) + " dB"; }

    float getShownCutDb(int band) const noexcept { return cut[(size_t)band]; }
    float getShownLiftDb(int band) const noexcept { return lift[(size_t)band]; }

    void visibilityChanged() override { updateTimer(); }
    void parentHierarchyChanged() override { updateTimer(); }

    void timerCallback() override {
        if (synth::ui::isScrolledOutOfView(*this))
            return;
        bool changed = false;
        for (int b = 0; b < numBands(); ++b) {
            const float c = quantise(source.getBandCutDb(b));
            const float l = quantise(source.getBandLiftDb(b));
            changed = changed || c != cut[(size_t)b] || l != lift[(size_t)b];
            cut[(size_t)b] = c;
            lift[(size_t)b] = l;
        }
        if (changed)
            repaint();
    }

    void paint(juce::Graphics& g) override {
        juce::Colour bg = juce::Colour(0xff14171C), cutColour = juce::Colours::orange, liftColour = juce::Colours::cyan;
        juce::Colour textColour = juce::Colours::lightgrey, captionColour = juce::Colours::lightgrey;
        if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel())) {
            const auto& c = lf->getTheme().colors;
            bg = c.bg1;
            cutColour = c.gateWire;
            liftColour = c.accent;
            textColour = c.textPrimary;
            captionColour = c.textMuted;
        }
        auto bounds = getLocalBounds().toFloat();
        g.setColour(captionColour);
        g.setFont(11.0f);
        g.drawText("Band gain", bounds.removeFromTop((float)kCaptionHeight).toNearestInt(),
                   juce::Justification::centredLeft, false);
        for (int b = 0; b < numBands(); ++b) {
            auto row = bounds.removeFromTop((float)kRowHeight);
            bounds.removeFromTop((float)kRowGap);
            g.setColour(captionColour);
            g.setFont(10.0f);
            g.drawText(source.getMeterBandName(b), row.removeFromLeft((float)kNameWidth).toNearestInt(),
                       juce::Justification::centredLeft, false);
            const auto bar = row.reduced(1.0f, 0.0f);
            g.setColour(bg);
            g.fillRoundedRectangle(bar, 2.0f);
            const float half = bar.getWidth() * 0.5f;
            const float centre = bar.getCentreX();
            const float cutWidth = toHalfFraction(cut[(size_t)b]) * half;
            const float liftWidth = toHalfFraction(lift[(size_t)b]) * half;
            if (cutWidth > 0.5f) {
                g.setColour(cutColour);
                g.fillRoundedRectangle(bar.withX(centre - cutWidth).withWidth(cutWidth), 2.0f);
            }
            if (liftWidth > 0.5f) {
                g.setColour(liftColour);
                g.fillRoundedRectangle(bar.withX(centre).withWidth(liftWidth), 2.0f);
            }
            g.setColour(captionColour.withAlpha(0.6f));
            g.fillRect(juce::Rectangle<float>(centre - 0.5f, bar.getY(), 1.0f, bar.getHeight()));
            g.setColour(textColour);
            const auto text = bar.reduced(4.0f, 0.0f).toNearestInt();
            g.drawText(cutText(cut[(size_t)b]), text, juce::Justification::centredLeft, false);
            g.drawText(liftText(lift[(size_t)b]), text, juce::Justification::centredRight, false);
        }
    }

private:
    int numBands() const { return juce::jlimit(0, BandMeterSource::kMaxBands, source.getNumMeterBands()); }

    void updateTimer() {
        if (isShowing()) {
            if (!isTimerRunning())
                startTimerHz(kRefreshHz);
        } else {
            stopTimer();
        }
    }

    static constexpr int kRefreshHz = 20;
    static constexpr float kMaxDb = 24.0f;
    static constexpr int kCaptionHeight = 14;
    static constexpr int kRowHeight = 14;
    static constexpr int kRowGap = 2;
    static constexpr int kNameWidth = 30;

    BandMeterSource& source;
    std::array<float, BandMeterSource::kMaxBands> cut{}, lift{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BandMeterComponent)
};
