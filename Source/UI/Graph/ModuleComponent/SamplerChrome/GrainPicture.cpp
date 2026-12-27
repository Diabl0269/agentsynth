// GrainPicture.cpp -- listening to the engine, the 30 Hz frames and the drawing of the grains on the card's wave.
#include "UI/Graph/ModuleComponent/SamplerChrome/GrainPicture.h"
#include "Modules/SamplerModule.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Graph/ModuleComponent/ModRingFades.h"
#include "UI/Layout/ScrolledOutOfView.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/ModuleViews/SampleWaveformComponent.h"
#include <cmath>

namespace synth::ui {

namespace {

constexpr int kFramesPerSecond = 30;
constexpr float kWaveAlphaUnderGrains = 0.38f;
constexpr float kMinLensWidth = 3.0f;
constexpr float kLensHeight = 4.4f;
constexpr float kRowStep = 3.2f;
constexpr float kEdge = 10.0f; // where a grain an octave or more away sits, from the top or bottom

// A lens one wide and one tall around the origin's left middle, its thickest point where the shape's window peaks
// early (Sharp) or in the middle (Hann, Smooth, which is narrower at the tips).
const juce::Path& unitLens(int shape) {
    static const std::array<juce::Path, 3> lenses = [] {
        std::array<juce::Path, 3> paths;
        const auto make = [](juce::Path& p, float peak, float tip) {
            p.startNewSubPath(0.0f, 0.0f);
            p.cubicTo(tip, 0.0f, peak * 0.5f, -0.5f, peak, -0.5f);
            p.cubicTo(peak + (1.0f - peak) * 0.5f, -0.5f, 1.0f - tip, 0.0f, 1.0f, 0.0f);
            p.cubicTo(1.0f - tip, 0.0f, peak + (1.0f - peak) * 0.5f, 0.5f, peak, 0.5f);
            p.cubicTo(peak * 0.5f, 0.5f, tip, 0.0f, 0.0f, 0.0f);
            p.closeSubPath();
        };
        make(paths[0], 0.5f, 0.04f);
        make(paths[1], 0.5f, 0.18f);
        make(paths[2], 0.2f, 0.0f);
        return paths;
    }();
    return lenses[(size_t)juce::jlimit(0, 2, shape)];
}

} // namespace

juce::Colour GrainPicture::sideColour(const synth::theme::Colors& colours, float pan) {
    const auto side = pan < 0.0f ? colours.hueViolet : colours.hueAmber;
    return colours.textPrimary.interpolatedWith(side, juce::jlimit(0.0f, 1.0f, std::abs(pan) * 1.5f));
}

GrainPicture::GrainPicture(Host host, SamplerModule& sampler, SampleWaveformComponent& wave)
    : host_(std::move(host))
    , sampler_(sampler)
    , wave_(wave)
    , feed_(sampler.getGrainFeed()) {
    synth::testmode::setStateProvider(wave_, [this](juce::DynamicObject& into) {
        into.setProperty("grainsListening", listening_);
        into.setProperty("grainFramesRunning", isTimerRunning());
        into.setProperty("grainsDrawn", drawn_);
        into.setProperty("grainPaintMicros", paintMicros_);
        into.setProperty("grainPaintMaxMicros", maxPaintMicros_);
    });
}

GrainPicture::~GrainPicture() {
    host_.repaint = [](juce::Rectangle<int>) {}; // the card is going
    stopTimer();
    synth::testmode::setStateProvider(wave_, [](juce::DynamicObject&) {}); // the provider above holds `this`
    releaseOverlays();
    if (listening_)
        feed_->detach();
}

bool GrainPicture::onScreen() const {
    if (offscreen_)
        return true;
    return wave_.isShowing() && !isScrolledOutOfView(wave_);
}

bool GrainPicture::granular() const {
    if (host_.covered && host_.covered())
        return false;
    const auto* mode = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&sampler_, "playMode"));
    return mode != nullptr && mode->getIndex() == SamplerModule::kModeGranular && sampler_.getSample() != nullptr;
}

void GrainPicture::poll() {
    if (!onScreen()) {
        stopListening();
        return;
    }
    if (!listening_) {
        if (granular())
            listen();
        return;
    }
    if (isTimerRunning())
        return;
    if (!granular()) {
        stopListening();
        return;
    }
    // A voice level left behind by a stopped audio device is not a sounding note: the clock has to move too.
    const bool running = feed_->getClock() != polledClock_;
    polledClock_ = feed_->getClock();
    bool sounding = feed_->getNumReady() > 0;
    for (int v = 0; v < synth::sampler::GrainFeed::kVoices; ++v)
        sounding = sounding || (running && feed_->getVoice(v).level > 0.0f);
    if (!sounding)
        return;
    lastFrameMs_ = juce::Time::getMillisecondCounterHiRes();
    startTimerHz(kFramesPerSecond);
    frame(0.0);
}

// Whatever was queued before anyone looked is old news.
void GrainPicture::listen() {
    feed_->drain([](const synth::sampler::GrainBirth&) {});
    feed_->attach();
    listening_ = true;
    sampleGeneration_ = sampler_.getSampleGeneration();
    wave_.setPlayheadHidden(true); // the read lines here say where each note reads
}

// Off screen, or nothing left to fade: stops at once, with nothing on the wave.
void GrainPicture::stopListening() {
    stopTimer();
    model_.clear();
    drawn_ = 0;
    if (holding_)
        host_.repaint(wave_.getBounds());
    releaseOverlays();
    if (!listening_)
        return;
    feed_->detach();
    listening_ = false;
    wave_.setPlayheadHidden(false);
}

void GrainPicture::timerCallback() {
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double seconds = juce::jlimit(0.0, 0.1, (now - lastFrameMs_) * 0.001);
    lastFrameMs_ = now;
    frame(seconds);
}

void GrainPicture::readFeed(double seconds) {
    const bool wanted = granular();
    const bool sameSample = sampler_.getSampleGeneration() == sampleGeneration_;
    sampleGeneration_ = sampler_.getSampleGeneration();
    if (!wanted || !sameSample) { // the grains of what was on the wave leave over the fade-out
        feed_->drain([](const synth::sampler::GrainBirth&) {});
        model_.releaseAll();
    } else {
        feed_->drain([this](const synth::sampler::GrainBirth& birth) { model_.add(birth); });
    }

    GrainPictureModel::Frame state;
    for (int v = 0; v < synth::sampler::GrainFeed::kVoices; ++v) {
        state.voices[(size_t)v] = feed_->getVoice(v);
        if (!wanted)
            state.voices[(size_t)v].level = 0.0f;
    }
    state.regionEnd = feed_->getRegionEnd();
    state.spray = feed_->getSpray();
    state.clock = feed_->getClock();
    state.blockSamples = feed_->getBlockSamples();
    state.sampleRate = feed_->getSampleRate();
    state.seconds = seconds;
    state.still = prefersReducedMotion() || motionMs(1.0, 1.0) <= 0.0;
    model_.step(state);
}

void GrainPicture::frame(double seconds) {
    if (!listening_ || !onScreen()) {
        stopListening();
        return;
    }
    readFeed(seconds);
    if (model_.isIdle()) {
        stopTimer();
        drawn_ = 0;
        releaseOverlays();
        if (!granular())
            stopListening();
    } else {
        holdOverlays();
    }
    host_.repaint(wave_.getBounds());
}

// Held while grains show: each leaves the card's picture and is drawn by the live layer, over the grains. The
// picture is re-rendered once here and once on release, never per frame.
void GrainPicture::holdOverlays() {
    holding_ = true;
    if (!host_.overWave)
        return;
    for (auto* part : host_.overWave()) {
        if (part == nullptr || dynamic_cast<RingedKnobPicture*>(part->getCachedComponentImage()) != nullptr)
            continue;
        part->setCachedComponentImage(new RingedKnobPicture(*part, *host_.card));
        part->repaint();
        held_.emplace_back(part);
    }
}

void GrainPicture::releaseOverlays() {
    holding_ = false;
    for (auto& part : held_)
        if (part != nullptr && dynamic_cast<RingedKnobPicture*>(part->getCachedComponentImage()) != nullptr) {
            part->setCachedComponentImage(nullptr);
            part->repaint();
        }
    held_.clear();
}

void GrainPicture::paintOverlays(juce::Graphics& g) {
    for (auto& part : held_) {
        if (part == nullptr || !part->isVisible())
            continue;
        auto* picture = dynamic_cast<RingedKnobPicture*>(part->getCachedComponentImage());
        if (picture == nullptr)
            continue;
        const juce::Graphics::ScopedSaveState state(g);
        g.setOrigin(part->getPosition());
        if (g.reduceClipRegion(part->getLocalBounds()))
            picture->paint(g);
    }
}

void GrainPicture::paint(juce::Graphics& g) {
    const auto bounds = wave_.getBounds();
    const float shown = wave_.isVisible() ? wave_.getAlpha() : 0.0f;
    if (!holding_ || shown <= 0.0f || !g.getClipBounds().intersects(bounds))
        return;
    const double started = juce::Time::getMillisecondCounterHiRes();
    const auto& colours = synth::theme::themeOf(wave_).colors;
    const auto area = bounds.toFloat();
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(bounds);
    const auto xAt = [area](float at) { return area.getX() + at * (area.getWidth() - 1.0f); };

    const float dim = model_.dim() * shown;
    g.setColour(colours.bg1.withAlpha((1.0f - kWaveAlphaUnderGrains) * dim));
    g.fillRect(area);

    juce::Path band; // one path, so overlapping notes shade once
    for (const auto& stretch : model_.sprayBand())
        band.addRectangle(xAt(stretch.from), area.getY(), xAt(stretch.to) - xAt(stretch.from), area.getHeight());
    g.setColour(colours.textPrimary.withAlpha(0.09f * dim));
    g.fillPath(band);

    for (const auto& line : model_.readLines()) {
        g.setColour(colours.textPrimary.withAlpha(0.8f * line.alpha * shown));
        g.fillRect(xAt(line.at), area.getY(), 1.0f, area.getHeight());
    }

    for (const auto& lens : model_.lenses())
        paintLens(g, lens, area, lens.alpha * shown);
    drawn_ = (int)model_.lenses().size();

    paintMicros_ = (juce::Time::getMillisecondCounterHiRes() - started) * 1000.0;
    maxPaintMicros_ = juce::jmax(maxPaintMicros_, paintMicros_);
}

juce::Rectangle<float> GrainPicture::lensBox(const GrainLens& lens, juce::Rectangle<float> area) {
    const float width = area.getWidth() - 1.0f;
    float left = area.getX() + lens.from * width;
    float length = (lens.to - lens.from) * width;
    if (length < kMinLensWidth) {
        left -= (kMinLensWidth - length) * 0.5f;
        length = kMinLensWidth;
    }
    left = juce::jlimit(area.getX(), juce::jmax(area.getX(), area.getRight() - length), left);
    const float reach = area.getHeight() * 0.5f - kEdge;
    const float middle =
        area.getCentreY() - juce::jlimit(-12.0f, 12.0f, lens.semitones) / 12.0f * reach + (float)lens.row * kRowStep;
    const float height = kLensHeight * lens.grow;
    return {left, middle - height * 0.5f, length, height};
}

void GrainPicture::paintLens(juce::Graphics& g, const GrainLens& lens, juce::Rectangle<float> area, float alpha) const {
    const auto& colours = synth::theme::themeOf(wave_).colors;
    const auto box = lensBox(lens, area);
    const float left = box.getX(), length = box.getWidth(), height = box.getHeight(), middle = box.getCentreY();
    const float width = area.getWidth() - 1.0f;
    const auto shape = [&](float y) { return juce::AffineTransform::scale(length, height).translated(left, y); };

    const auto colour = sideColour(colours, lens.pan);
    g.setColour(colour.withAlpha(alpha * 0.75f));
    g.fillPath(unitLens(lens.shape), shape(middle));
    if (lens.core >= 0.0f) { // where it reads now
        const float x = juce::jlimit(left, left + length, area.getX() + lens.core * width);
        g.setColour(colour.withAlpha(alpha));
        g.fillEllipse(x - height * 0.35f, middle - height * 0.35f, height * 0.7f, height * 0.7f);
    }
}

} // namespace synth::ui
