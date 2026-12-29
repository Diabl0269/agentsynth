// LaunchControlRenderer: diff-only output, like the Mackie Control's SurfaceRenderer.
#include "LaunchControlRenderer.h"

namespace synth::midi {

namespace {

constexpr int kNameAndValue = 1;
constexpr int kTitleNameAndValue = 2;
constexpr float kUnlitBrightness = 0.16f;
constexpr int kPanCentre = 64;

// The screen targets of the knobs and faders are their own CC numbers.
int displayTargetOf(int index) { return lcxl::specOf(index).number; }

juce::Colour lightOf(const LaunchControlJob& job, int index) {
    if (!job.available)
        return juce::Colours::black;
    if (index < lcxl::kFader)
        return job.colour;
    return job.lit ? job.litColour : job.colour.withMultipliedBrightness(kUnlitBrightness);
}

juce::String modeName(LaunchControlMode mode) { return mode == LaunchControlMode::control ? "Control" : "Mixer"; }

} // namespace

int knobPositionOf(const LaunchControlJob& job) noexcept {
    if (job.kind != LaunchControlJob::Kind::pan)
        return juce::roundToInt(job.value * 127.0f);
    return job.value <= 0.5f ? juce::roundToInt(job.value * 2.0f * kPanCentre)
                             : kPanCentre + juce::roundToInt((job.value - 0.5f) * 2.0f * (127 - kPanCentre));
}

float knobValueFrom(LaunchControlJob::Kind kind, int value7) noexcept {
    const int v = juce::jlimit(0, 127, value7);
    if (kind != LaunchControlJob::Kind::pan)
        return static_cast<float>(v) / 127.0f;
    return v <= kPanCentre ? 0.5f * static_cast<float>(v) / kPanCentre
                           : 0.5f + 0.5f * static_cast<float>(v - kPanCentre) / (127 - kPanCentre);
}

void LaunchControlRenderer::selectMode(LaunchControlMode mode) {
    if (mode != LaunchControlMode::custom)
        send(lcxl::selectMode(mode == LaunchControlMode::control ? lcxl::kModeControl : lcxl::kModeMixer));
}

void LaunchControlRenderer::start(LaunchControlMode mode) {
    forgetAll();
    send(lcxl::faderPickupOff());
    selectMode(mode);
}

void LaunchControlRenderer::forget(int index) {
    const auto i = static_cast<std::size_t>(index);
    lights_[i] = -1;
    if (i < positions_.size())
        positions_[i] = -1;
    if (i < texts_.size())
        texts_[i].known = false;
}

void LaunchControlRenderer::forgetAll() {
    for (int i = 0; i < lcxl::kControlCount; ++i)
        forget(i);
    stationary_.known = false;
    displaysConfigured_ = false;
}

void LaunchControlRenderer::sendTexts(int target, Texts& texts,
                                      const std::array<juce::String, lcxl::kScreenFields>& now, int fieldCount) {
    for (int field = 0; field < fieldCount; ++field) {
        const auto f = static_cast<std::size_t>(field);
        if (texts.known && texts.sent[f] == now[f])
            continue;
        send(lcxl::displayText(target, field, now[f]));
        texts.sent[f] = now[f];
    }
    texts.known = true;
}

// A control the user assigned keeps its position echo from RemoteEngine; the faders have no light and no motor.
void LaunchControlRenderer::render(const LaunchControlJobs& jobs, const HeldKnobs& held) {
    if (jobs.mode == LaunchControlMode::custom)
        return;
    if (!displaysConfigured_) {
        for (int i = 0; i < lcxl::kTopButton; ++i)
            send(lcxl::configureDisplay(displayTargetOf(i), kTitleNameAndValue, true));
        send(lcxl::configureDisplay(lcxl::kStationaryTarget, kNameAndValue, false));
        send(lcxl::configureDisplay(lcxl::kTemporaryTarget, kTitleNameAndValue, false));
        displaysConfigured_ = true;
    }
    for (int i = 0; i < lcxl::kControlCount; ++i) {
        const auto& job = jobs.controls[static_cast<std::size_t>(i)];
        const auto index = static_cast<std::size_t>(i);
        if (i < lcxl::kFader || i >= lcxl::kTopButton) {
            const auto colour = lightOf(job, i);
            if (const int rgb = static_cast<int>(colour.getARGB() & 0xffffffu); lights_[index] != rgb) {
                send(lcxl::light(i, colour));
                lights_[index] = rgb;
            }
        }
        if (i < lcxl::kFader && !job.own && !held.test(index)) {
            if (const int position = job.available ? knobPositionOf(job) : 0; positions_[index] != position) {
                send(lcxl::knobPosition(i, position));
                positions_[index] = position;
            }
        }
        if (i < lcxl::kTopButton)
            sendTexts(displayTargetOf(i), texts_[index], {job.label, job.setting, job.valueText}, lcxl::kScreenFields);
    }
    const auto& atRest = jobs.title.isNotEmpty() ? jobs.title : jobs.rows[lcxl::kKnobRows].place;
    sendTexts(lcxl::kStationaryTarget, stationary_, {modeName(jobs.mode), atRest, {}}, 2);
}

void LaunchControlRenderer::flash(const juce::String& title, const juce::String& name, const juce::String& value) {
    int field = 0;
    for (const auto& text : {title, name, value})
        send(lcxl::displayText(lcxl::kTemporaryTarget, field++, text));
    send(lcxl::showDisplay(lcxl::kTemporaryTarget));
}

} // namespace synth::midi
