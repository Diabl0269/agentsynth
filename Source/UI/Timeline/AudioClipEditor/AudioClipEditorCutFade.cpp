// AudioClipEditorCutFade: see the header.

#include "AudioClipEditorCutFade.h"

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
const synth::Clip* find(const synth::Track& track, synth::ClipId id) {
    const auto it = std::find_if(track.clips.begin(), track.clips.end(), [id](const auto& c) { return c.id == id; });
    return it != track.clips.end() ? &*it : nullptr;
}
} // namespace

AudioClipEditorCutFade::AudioClipEditorCutFade(juce::Component& owner)
    : owner_(owner)
    , updater_(&owner) {}

AudioClipEditorCutFade::~AudioClipEditorCutFade() { driver_.stop(updater_); }

bool AudioClipEditorCutFade::differs(const synth::Track& track, const std::vector<synth::ClipId>& ids) const {
    if (ids != ids_)
        return true;
    return std::any_of(ids.begin(), ids.end(), [&](synth::ClipId id) {
        const auto* a = find(track_, id);
        const auto* b = find(track, id);
        return a == nullptr || b == nullptr || a->startBeat != b->startBeat || a->lengthBeats != b->lengthBeats ||
               a->muted != b->muted || a->assetRef != b->assetRef || std::abs(a->gainDb - b->gainDb) > 1.0e-9;
    });
}

void AudioClipEditorCutFade::notePaintedGain(synth::ClipId id, double gainDb) noexcept {
    for (auto& clip : track_.clips)
        if (clip.id == id)
            clip.gainDb = gainDb;
}

void AudioClipEditorCutFade::remember(const synth::Track& track, const std::vector<synth::ClipId>& ids) {
    track_ = track;
    ids_ = ids;
}

void AudioClipEditorCutFade::start(juce::Image before) {
    driver_.stop(updater_);
    before_ = std::move(before);
    alpha_ = 1.0f;
    owner_.repaint();
    if (!FadeVisibility::canAnimateIn(&owner_)) {
        stop();
        return;
    }
    driver_.start(
        updater_, motionMs(ClipLaneEnterExit::kExitMs, ClipLaneEnterExit::kReducedMs), [](float t) { return t; },
        [this](float t) {
            alpha_ = 1.0f - easeInCubic(t);
            owner_.repaint();
        },
        [this] {
            alpha_ = 0.0f;
            before_ = {};
            owner_.repaint();
        });
}

void AudioClipEditorCutFade::stop() {
    driver_.stop(updater_);
    alpha_ = 0.0f;
    before_ = {};
    owner_.repaint();
}

void AudioClipEditorCutFade::paint(juce::Graphics& g) {
    if (alpha_ <= 0.0f || before_.isNull())
        return;
    juce::Graphics::ScopedSaveState state(g);
    g.setOpacity(alpha_);
    g.drawImage(before_, owner_.getLocalBounds().toFloat());
}

} // namespace synth::ui
