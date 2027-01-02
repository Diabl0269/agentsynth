// PolarityMarks.cpp -- which outputs carry a user-set polarity, and the fade of their marks.
#include "PolarityMarks.h"
#include "Modules/LFOModule.h"
#include "Modules/MacroControlModule.h"
#include "Modules/Snapshots/RestingValue.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include <algorithm>

namespace synth {

namespace {

juce::AudioParameterBool* boolParam(juce::AudioProcessor& module, const juce::String& id) {
    for (auto* p : module.getParameters())
        if (auto* b = dynamic_cast<juce::AudioParameterBool*>(p); b != nullptr && b->paramID == id)
            return b;
    return nullptr;
}

// A modulated snapshot ring flips a stored switch every block; the marks say where it rests.
bool isOn(const juce::AudioParameterBool& param) { return restingValueOf(param) >= 0.5f; }

} // namespace

// Macros: each controller's own Bipolar. LFO: its one output follows the module's Bipolar switch. Every other source
// is left out on purpose: the base class answers "bipolar" for a whole module by default, which would mark every
// oscillator and envelope whose range is fixed by what it is.
juce::AudioParameterBool* polaritySwitch(juce::AudioProcessor& module, int channel) {
    if (auto* macros = dynamic_cast<MacroControlModule*>(&module))
        return channel >= 0 && channel < MacroControlModule::kMaxMacros ? macros->getBipolarParameter(channel)
                                                                        : nullptr;
    if (dynamic_cast<LFOModule*>(&module) != nullptr)
        return channel == 0 ? boolParam(module, "bipolar") : nullptr;
    return nullptr;
}

std::optional<bool> switchablePolarity(const juce::AudioProcessor& module, int channel) {
    if (auto* param = polaritySwitch(const_cast<juce::AudioProcessor&>(module), channel))
        return isOn(*param);
    return std::nullopt;
}

juce::String polarityRangeWords(const juce::AudioProcessor& module, int channel) {
    const auto polarity = switchablePolarity(module, channel);
    if (!polarity.has_value())
        return {};
    return *polarity ? ", bipolar, -1 to +1" : ", 0 to 1";
}

// Built with the module's switches as they are: a card built for a loaded project, or rebuilt for a new layout,
// shows its marks at once, never fades them in.
PolarityMarks::PolarityMarks(juce::Component& card, juce::AudioProcessor& module)
    : card_(card)
    , updater_(&card) {
    const int outputs = std::max(1, module.getTotalNumOutputChannels());
    for (int ch = 0; ch < outputs; ++ch)
        if (auto* param = polaritySwitch(module, ch)) {
            const bool on = isOn(*param);
            channels_.push_back({ch, param, on, on ? 1.0f : 0.0f});
            param->addListener(this);
        }
}

PolarityMarks::~PolarityMarks() {
    release(true);
    driver_.stop(updater_);
}

void PolarityMarks::release(bool processorAlive) {
    cancelPendingUpdate();
    if (processorAlive)
        for (auto& c : channels_)
            c.param->removeListener(this);
    channels_.clear();
}

float PolarityMarks::shown(const Channel& c) const {
    const float aim = c.on ? 1.0f : 0.0f;
    return c.from + (aim - c.from) * e_;
}

float PolarityMarks::mark(int channel) const {
    for (const auto& c : channels_)
        if (c.channel == channel)
            return shown(c);
    return 0.0f;
}

void PolarityMarks::refreshNow() {
    cancelPendingUpdate();
    handleAsyncUpdate();
}

// A flip mid-fade continues from the marks on screen. The fade is alpha and the arc's origin only (nothing moves on
// the card), so Reduce Motion keeps a short linear one; Animations Off and a card off screen land at once.
void PolarityMarks::handleAsyncUpdate() {
    bool changed = false;
    for (const auto& c : channels_)
        changed = changed || isOn(*c.param) != c.on;
    if (!changed)
        return;
    for (auto& c : channels_) {
        c.from = shown(c);
        c.on = isOn(*c.param);
    }
    e_ = 0.0f;
    if (!ui::FadeVisibility::canAnimateIn(card_.getParentComponent())) {
        land();
    } else {
        const bool reduced = ui::prefersReducedMotion();
        driver_.start(
            updater_, std::max(1.0, ui::motionMs(kMs, kReducedMs)),
            [reduced](float t) { return reduced ? t : ui::easeOutCubic(t); },
            [this](float e) {
                e_ = e;
                if (onMarksChanged)
                    onMarksChanged();
            },
            [this] { land(); });
        if (onMarksChanged)
            onMarksChanged();
    }
    if (onPolarityChanged)
        onPolarityChanged();
}

void PolarityMarks::land() {
    for (auto& c : channels_)
        c.from = c.on ? 1.0f : 0.0f;
    e_ = 1.0f;
    if (onMarksChanged)
        onMarksChanged();
}

} // namespace synth
