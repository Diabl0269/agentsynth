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
constexpr float kEdge = 10.0f;      // where a grain an octave or more away sits, from the top or bottom
constexpr float kCopyOffset = 2.0f; // how far a unison shadow sits above or below its grain at no detune
constexpr float kCopyDetune = 2.0f; // and how much further per semitone between the lowest and highest copy

// A lens one wide and one tall around the origin's left middle, its thickest point where the shape's window peaks
// early (Sharp) or in the middle (Hann, Smooth, which is narrower at the tips).
struct LensCurve {
    float peak, tip;
};
constexpr std::array<LensCurve, 3> kLensCurves{{{0.5f, 0.04f}, {0.5f, 0.18f}, {0.2f, 0.0f}}};

int curveIndex(int shape) { return juce::jlimit(0, (int)kLensCurves.size() - 1, shape); }

const juce::Path& unitLens(int shape) {
    static const std::array<juce::Path, 3> lenses = [] {
        std::array<juce::Path, 3> paths;
        for (size_t i = 0; i < paths.size(); ++i) {
            auto& p = paths[i];
            const float peak = kLensCurves[i].peak, tip = kLensCurves[i].tip;
            p.startNewSubPath(0.0f, 0.0f);
            p.cubicTo(tip, 0.0f, peak * 0.5f, -0.5f, peak, -0.5f);
            p.cubicTo(peak + (1.0f - peak) * 0.5f, -0.5f, 1.0f - tip, 0.0f, 1.0f, 0.0f);
            p.cubicTo(1.0f - tip, 0.0f, peak + (1.0f - peak) * 0.5f, 0.5f, peak, 0.5f);
            p.cubicTo(peak * 0.5f, 0.5f, tip, 0.0f, 0.0f, 0.0f);
            p.closeSubPath();
        }
        return paths;
    }();
    return lenses[(size_t)curveIndex(shape)];
}

// How far the unit lens reaches from its middle line at `u` (0..1): the same curves as unitLens, solved for x.
float halfHeightAt(int shape, float u) {
    if (!(u > 0.0f && u < 1.0f))
        return 0.0f;
    const auto [peak, tip] = kLensCurves[(size_t)curveIndex(shape)];
    const bool rising = u <= peak;
    const float x1 = rising ? tip : peak + (1.0f - peak) * 0.5f, x2 = rising ? peak * 0.5f : 1.0f - tip;
    const float x0 = rising ? 0.0f : peak, x3 = rising ? peak : 1.0f;
    const auto bezier = [](float a, float b, float c, float d, float t) {
        const float r = 1.0f - t;
        return r * r * r * a + 3.0f * r * r * t * b + 3.0f * r * t * t * c + t * t * t * d;
    };
    float low = 0.0f, high = 1.0f;
    for (int i = 0; i < 20; ++i) {
        const float mid = 0.5f * (low + high);
        (bezier(x0, x1, x2, x3, mid) < u ? low : high) = mid;
    }
    const float t = 0.5f * (low + high);
    return rising ? bezier(0.0f, 0.0f, 0.5f, 0.5f, t) : bezier(0.5f, 0.5f, 0.0f, 0.0f, t);
}

} // namespace

juce::Colour GrainPicture::sideColour(const synth::theme::Colors& colours, float pan) {
    const auto side = pan < 0.0f ? colours.hueViolet : colours.hueAmber;
    return colours.textPrimary.interpolatedWith(side, juce::jlimit(0.0f, 1.0f, std::abs(pan) * 2.5f));
}

juce::Path GrainPicture::lensOutline(int shape, juce::Rectangle<float> box) {
    juce::Path path = unitLens(shape);
    path.applyTransform(
        juce::AffineTransform::scale(box.getWidth(), box.getHeight()).translated(box.getX(), box.getCentreY()));
    return path;
}

juce::Rectangle<float> GrainPicture::dotBox(int shape, juce::Rectangle<float> box, float x) {
    if (box.getWidth() <= 0.0f)
        return {};
    const auto reach = [&](float at) {
        return box.getHeight() * halfHeightAt(shape, (at - box.getX()) / box.getWidth());
    };
    const juce::Point<float> centre(juce::jlimit(box.getX(), box.getRight(), x), box.getCentreY());
    // As big as the lens there allows, shrunk until the circle's sides are inside the outline too.
    float radius = 0.7f * reach(centre.x);
    for (int attempt = 0; attempt < 8; ++attempt) {
        bool fits = true;
        for (const float side : {-0.9f, -0.6f, -0.3f, 0.3f, 0.6f, 0.9f})
            fits = fits && reach(centre.x + side * radius) >= radius * std::sqrt(1.0f - side * side);
        if (fits)
            break;
        radius *= 0.75f;
    }
    if (!(radius > 0.05f))
        return {};
    return juce::Rectangle<float>(2.0f * radius, 2.0f * radius).withCentre(centre);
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

    if (lens.copies > 1) { // unison: a shadow above and below, apart by the detune, tinted by how wide they sit
        const float apart = kCopyOffset + kCopyDetune * juce::jlimit(0.0f, 2.0f, lens.detune) + height * 0.25f;
        g.setColour(sideColour(colours, lens.pan - lens.spread).withAlpha(alpha * 0.35f));
        g.fillPath(unitLens(lens.shape), shape(middle - apart));
        g.setColour(sideColour(colours, lens.pan + lens.spread).withAlpha(alpha * 0.35f));
        g.fillPath(unitLens(lens.shape), shape(middle + apart));
    }

    const auto colour = sideColour(colours, lens.pan);
    g.setColour(colour.withAlpha(alpha * 0.75f));
    g.fillPath(unitLens(lens.shape), shape(middle));
    if (lens.core >= 0.0f) { // where it reads now
        const auto dot = dotBox(lens.shape, box, area.getX() + lens.core * width);
        if (!dot.isEmpty()) { // fades with the lens's own height, so there is nothing at the tips
            g.setColour(colour.withAlpha(alpha * juce::jlimit(0.0f, 1.0f, dot.getHeight() / (0.7f * height))));
            g.fillEllipse(dot);
        }
    }
}

} // namespace synth::ui
