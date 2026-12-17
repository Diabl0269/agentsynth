// ShapedOutputRing.cpp -- the ring round an output jack whose curves are bent: state, fade, paint and tooltip.
// docs/layout/cables.md#shaped-outputs.

#include "ShapedOutputRing.h"

#include <vector>

namespace synth::ui {

ShapedOutputRing::ShapedOutputRing(juce::Component& card)
    : card_(card) {}

ShapedOutputRing::~ShapedOutputRing() = default;

// A FadeAmount repaints its owner itself; this one names an empty area and repaints the live layer instead, so a frame
// of the fade never re-draws the card's picture.
bool ShapedOutputRing::set(const std::map<int, ShapedOutput>& now, bool enabled) {
    bool changed = enabled != enabled_;
    std::vector<int> touched;
    enabled_ = enabled;
    for (const auto& [channel, state] : now) {
        auto& entry = entries_[channel];
        if (!(entry.state == state)) {
            changed = true;
            touched.push_back(channel);
        }
        entry.state = state;
    }
    for (auto it = entries_.begin(); it != entries_.end();) {
        auto& [channel, entry] = *it;
        if (now.count(channel) == 0 && entry.state.shaped()) {
            entry.state = {};
            changed = true;
            touched.push_back(channel);
        }
        const bool shown = enabled_ && entry.state.shaped();
        if (entry.fade == nullptr && shown) {
            entry.fade = std::make_unique<FadeAmount>(card_);
            entry.fade->repaintArea = [] { return juce::Rectangle<int>(); };
            const int ch = channel;
            entry.fade->onFrame = [this, ch] {
                if (repaintLive && jackArea)
                    repaintLive(jackArea(ch).expanded(2));
            };
        }
        if (entry.fade != nullptr)
            entry.fade->setShown(shown);
        if (entry.fade != nullptr && !shown && !entry.fade->isFading() && entry.fade->value() <= 0.0f)
            entry.fade.reset();
        if (entry.fade == nullptr && !entry.state.shaped())
            it = entries_.erase(it);
        else
            ++it;
    }
    if (enabled != lastEnabledSeen_) {
        lastEnabledSeen_ = enabled;
        for (const auto& [channel, entry] : entries_)
            touched.push_back(channel);
    }
    if (repaintLive && jackArea)
        for (const int channel : touched)
            repaintLive(jackArea(channel).expanded(2)); // the first frame of a fade, or the landing of one
    return changed;
}

bool ShapedOutputRing::drawsAnything() const noexcept {
    for (const auto& [channel, entry] : entries_)
        if (entry.fade != nullptr && (entry.fade->value() > 0.0f || entry.fade->isFading()))
            return true;
    return false;
}

float ShapedOutputRing::alphaFor(int channel) const {
    const auto it = entries_.find(channel);
    return it != entries_.end() && it->second.fade != nullptr ? it->second.fade->value() : 0.0f;
}

const ShapedOutput& ShapedOutputRing::stateFor(int channel) const {
    static const ShapedOutput none;
    const auto it = entries_.find(channel);
    return it != entries_.end() ? it->second.state : none;
}

// Cables are counted, never channels. A knob's own curve alone is "Curve on all cables".
juce::String ShapedOutputRing::tooltipText(const ShapedOutput& state) {
    if (state.cables == 1)
        return "1 shaped cable";
    if (state.cables > 1)
        return juce::String(state.cables) + " shaped cables";
    return state.knobBent ? "Curve on all cables" : juce::String();
}

juce::String ShapedOutputRing::tooltipFor(int channel) const {
    return enabled_ ? tooltipText(stateFor(channel)) : juce::String();
}

void ShapedOutputRing::paint(juce::Graphics& g, juce::Colour ink,
                             const std::function<juce::Point<float>(int)>& centreOf) const {
    for (const auto& [channel, entry] : entries_) {
        const float alpha = entry.fade != nullptr ? entry.fade->value() : 0.0f;
        if (alpha <= 0.0f)
            continue;
        const auto c = centreOf(channel);
        g.setColour(ink.withMultipliedAlpha(alpha));
        g.drawEllipse(c.x - kRadius, c.y - kRadius, kRadius * 2.0f, kRadius * 2.0f, kStroke);
    }
}

void ShapedOutputRing::addState(juce::DynamicObject& into) const {
    int cables = 0, knobs = 0;
    float strongest = 0.0f;
    juce::StringArray rings;
    for (const auto& [channel, entry] : entries_) {
        cables += entry.state.cables;
        knobs += entry.state.knobBent ? 1 : 0;
        const float alpha = alphaFor(channel);
        strongest = juce::jmax(strongest, alpha);
        if (alpha > 0.0f)
            rings.add(juce::String(channel) + ":" + juce::String(alpha, 3));
    }
    into.setProperty("shapedCables", cables);
    into.setProperty("shapedKnobs", knobs);
    into.setProperty("ringAlpha", juce::String(strongest, 3));
    into.setProperty("rings", rings.joinIntoString(","));
}

} // namespace synth::ui
