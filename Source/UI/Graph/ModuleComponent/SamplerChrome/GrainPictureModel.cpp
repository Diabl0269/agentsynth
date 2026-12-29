// GrainPictureModel.cpp -- the grain picture's clock, each grain's life on screen, the read lines and Spray's reach.
//
// The clock follows the engine's sample time one block behind, so a large audio buffer's grains appear one after
// another rather than all at once, and keeps running by itself when the engine stops publishing.
#include "UI/Graph/ModuleComponent/SamplerChrome/GrainPictureModel.h"
#include "Modules/Sampler/SamplerGrainCloud.h"
#include <algorithm>
#include <cmath>
#include <juce_core/juce_core.h>

namespace synth::ui {

namespace {

float wrapped(float value, float end) {
    if (!(end > 0.0f))
        return 0.0f;
    const float w = std::fmod(value, end);
    return w < 0.0f ? w + end : w;
}

// The grain's own window, matched to a peak of 1 so every shape reaches full brightness.
float windowAt(int shape, float phase) {
    return juce::jlimit(
        0.0f, 1.0f, synth::sampler::grainWindow((synth::sampler::GrainShape)shape, juce::jlimit(0.0f, 1.0f, phase)));
}

// The stretches of [0, end) a range covers once it wraps round the region.
int wrapStretch(float from, float to, float end, std::array<GrainStretch, 2>& out) {
    if (to - from >= end) {
        out[0] = {0.0f, end};
        return 1;
    }
    if (from < 0.0f) {
        out[0] = {0.0f, std::max(0.0f, to)};
        out[1] = {end + from, end};
        return 2;
    }
    if (to > end) {
        out[0] = {from, end};
        out[1] = {0.0f, to - end};
        return 2;
    }
    out[0] = {from, to};
    return 1;
}

} // namespace

GrainPictureModel::GrainPictureModel() {
    grains_.reserve((size_t)kPool);
    lenses_.reserve((size_t)kPool * 2);
    readLines_.reserve(level_.size());
    band_.reserve(level_.size() * 2);
}

void GrainPictureModel::add(const synth::sampler::GrainBirth& birth) {
    if ((int)grains_.size() >= kPool)
        grains_.erase(grains_.begin());
    Grain grain;
    grain.birth = birth;
    grain.row = (int)(serial_++ % 3u) - 1;
    grains_.push_back(grain);
}

void GrainPictureModel::releaseAll() noexcept {
    for (auto& g : grains_)
        g.released = true;
}

void GrainPictureModel::clear() noexcept {
    grains_.clear();
    lenses_.clear();
    readLines_.clear();
    band_.clear();
    level_.fill(0.0f);
    dim_ = 0.0f;
    lastClock_ = -1;
    stalled_ = 0.0;
}

bool GrainPictureModel::isIdle() const noexcept {
    return grains_.empty() && dim_ <= 0.0f &&
           std::all_of(level_.begin(), level_.end(), [](float l) { return l <= 0.0f; });
}

void GrainPictureModel::follow(const Frame& frame) {
    const double step = frame.seconds * frame.sampleRate;
    if (frame.clock == lastClock_) {
        time_ += step;
        stalled_ += frame.seconds;
        return;
    }
    stalled_ = 0.0;
    const double target = (double)(frame.clock - frame.blockSamples);
    const double error = target - (time_ + step);
    if (lastClock_ < 0 || std::abs(error) > 0.25 * frame.sampleRate)
        time_ = target;
    else
        time_ += step + 0.2 * error;
    lastClock_ = frame.clock;
}

void GrainPictureModel::step(const Frame& frame) {
    follow(frame);
    for (size_t v = 0; v < level_.size(); ++v) {
        const float target = stalled_ < kStall ? frame.voices[v].level : 0.0f;
        if (frame.still)
            level_[v] = target > 0.0f ? 1.0f : 0.0f;
        else if (target > level_[v]) // never 0 on the way up, so a note just started does not read as idle
            level_[v] = std::min(target, level_[v] + std::max(0.001f, (float)(frame.seconds / kFadeIn)));
        else
            level_[v] = std::max(target, level_[v] - (float)(frame.seconds / kRelease));
    }
    advanceGrains(frame);
    keepLoudest(frame.still);
    buildVoiceMarks(frame);

    const bool sounding = !lenses_.empty() || !readLines_.empty();
    const float target = sounding ? 1.0f : 0.0f;
    if (frame.still)
        dim_ = target;
    else if (target > dim_)
        dim_ = std::min(target, dim_ + (float)(frame.seconds / 0.16));
    else
        dim_ = std::max(target, dim_ - (float)(frame.seconds / kRelease));
}

void GrainPictureModel::advanceGrains(const Frame& frame) {
    lenses_.clear();
    size_t kept = 0;
    for (auto& g : grains_) {
        const auto& birth = g.birth;
        const double age = (time_ - (double)birth.time) / std::max(1.0, frame.sampleRate);
        const double life = std::max((double)birth.seconds, frame.still ? kStillMinLife : kMinLife);
        const auto voice = (size_t)birth.voice;
        const bool stale = g.released || frame.voices[voice].generation != birth.generation;

        if (g.shown < 0.0) {
            if (stale || age > life)
                continue; // gone before it was ever drawn
            if (age >= 0.0)
                g.shown = 0.0;
        } else {
            g.shown += frame.seconds;
            if (stale)
                g.leaving += frame.seconds;
            if (g.shown >= life || g.leaving >= (frame.still ? 1.0e-9 : kFadeOut))
                continue;
        }

        if (g.shown >= 0.0) {
            const float gain = juce::jlimit(0.0f, 1.0f, birth.gain);
            const float window = windowAt(birth.shape, (float)(g.shown / life));
            const float loudness = gain * (frame.still ? 1.0f : window) * level_[voice];
            float alpha = 0.75f * gain, grow = 1.0f;
            if (!frame.still) {
                const double in = (g.shown + 0.5 * frame.seconds) / kFadeIn;
                const double out = std::min((life - g.shown) / kFadeOut, 1.0 - g.leaving / kFadeOut);
                const float fade = juce::jlimit(0.0f, 1.0f, (float)std::min(in, out));
                alpha = (0.18f + 0.82f * window) * gain * fade;
                grow = 0.5f + 0.5f * fade;
            }
            alpha *= level_[voice];
            if (alpha > 0.0f)
                addLenses(g, frame, alpha, grow, loudness);
        }
        grains_[kept++] = g;
    }
    grains_.resize(kept);
}

// Past the cap the quietest are not drawn, and those just above the cut thin out towards it, so a lens crossing the cut
// fades rather than pops. Under Reduce Motion the cut is plain.
void GrainPictureModel::keepLoudest(bool still) {
    if ((int)lenses_.size() <= kMaxDrawn)
        return;
    const auto louder = [](const GrainLens& a, const GrainLens& b) { return a.loudness > b.loudness; };
    std::nth_element(lenses_.begin(), lenses_.begin() + kMaxDrawn, lenses_.end(), louder);
    const float cut = std::min_element(lenses_.begin() + kMaxDrawn, lenses_.end(), louder)->loudness;
    lenses_.resize((size_t)kMaxDrawn);
    if (still)
        return;
    for (auto& lens : lenses_)
        lens.alpha *= juce::jlimit(0.0f, 1.0f, (lens.loudness - cut) / (kCapRamp * cut + 1.0e-4f));
}

void GrainPictureModel::addLenses(const Grain& grain, const Frame& frame, float alpha, float grow, float loudness) {
    const auto& birth = grain.birth;
    const float end = juce::jlimit(0.0f, 1.0f, frame.regionEnd);
    if (!(end > 0.0f))
        return;
    const float start = wrapped(birth.start, end);
    // Over its time on screen, as the window: a short grain stays kMinLife, and its dot must not park at the end.
    const double life = std::max((double)birth.seconds, frame.still ? kStillMinLife : kMinLife);
    const float progress = juce::jlimit(0.0f, 1.0f, (float)(grain.shown / life));
    const float core = wrapped(start + birth.span * progress, end);

    GrainLens lens;
    lens.semitones = birth.semitones;
    lens.pan = birth.pan;
    lens.alpha = alpha;
    lens.grow = grow;
    lens.loudness = loudness;
    lens.detune = birth.detune;
    lens.spread = birth.spread;
    lens.copies = birth.copies;
    lens.shape = birth.shape;
    lens.row = grain.row;

    std::array<GrainStretch, 2> parts{};
    const float other = start + birth.span;
    const int count = wrapStretch(std::min(start, other), std::max(start, other), end, parts);
    bool placed = false;
    for (int i = 0; i < count; ++i) {
        lens.from = parts[(size_t)i].from;
        lens.to = parts[(size_t)i].to;
        const bool here = !placed && core >= lens.from && core <= lens.to;
        lens.core = here ? core : -1.0f;
        placed = placed || here;
        lenses_.push_back(lens);
    }
}

void GrainPictureModel::buildVoiceMarks(const Frame& frame) {
    readLines_.clear();
    band_.clear();
    const float end = juce::jlimit(0.0f, 1.0f, frame.regionEnd);
    const float reach = juce::jlimit(0.0f, 1.0f, frame.spray) * end;
    for (size_t v = 0; v < level_.size(); ++v) {
        if (level_[v] <= 0.0f)
            continue;
        const float centre = frame.voices[v].centre;
        readLines_.push_back({centre, level_[v]});
        const float own = reach * level_[v]; // grows and shrinks with its note, never pops
        if (!(own > 0.0f))
            continue;
        std::array<GrainStretch, 2> parts{};
        const float at = wrapped(centre, end);
        const int count = wrapStretch(at - own, at + own, end, parts);
        for (int i = 0; i < count; ++i)
            band_.push_back(parts[(size_t)i]);
    }
}

} // namespace synth::ui
