// TimelineClipLaneProcess.cpp -- ClipProcess: Reverse and Normalize in the clip lanes (see the header).

#include "TimelineClipLaneProcess.h"
#include "Timeline/ClipSourceTime.h"

#include "AppUndoManager.h"
#include "ClipFadeGainHandles.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/AudioClipProcess.h"
#include "Timeline/ClipPitch.h"
#include "Timeline/ZeroCrossing.h"
#include "TimelineClipLaneArea.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include "WaveformSampleCache.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
using clipprocess::kNormalizeActionId;
using clipprocess::kNormalizeFallback;
using clipprocess::kNormalizeToActionId;
using clipprocess::kPitchDownActionId;
using clipprocess::kPitchDownFallback;
using clipprocess::kPitchUpActionId;
using clipprocess::kPitchUpFallback;
using clipprocess::kReverseActionId;
using clipprocess::kReverseFallback;

constexpr double kZeroWindowSeconds = 0.01;
// Read in whole chunks, so one block serves a long drag instead of a read per mouse move.
constexpr std::int64_t kZeroReadChunk = 1 << 16;
constexpr double kPitchKeyStepSemitones = 1.0;
} // namespace

ClipProcess::ClipProcess(TimelineClipLaneArea& lane)
    : lane_(lane)
    , morph_(lane) {}

// The audio clips (not on a frozen track) among `ids`: what an item or a key may act on.
std::vector<synth::ClipId> ClipProcess::processable(const std::vector<synth::ClipId>& ids) const {
    std::vector<synth::ClipId> out;
    const auto* doc = lane_.doc_;
    if (doc == nullptr)
        return out;
    for (const auto id : ids) {
        const auto* clip = doc->getClip(id);
        if (clip != nullptr && !clip->assetRef.isEmpty() && !TrackFreezeUi::refuseClipEdit(lane_.freezeUi_, *doc, id))
            out.push_back(id);
    }
    return out;
}

bool ClipProcess::run(bool reverse, const std::vector<synth::ClipId>& ids) {
    const auto& callback = reverse ? onReverse : onNormalize;
    if (!callback)
        return false;
    const auto targets = processable(ids);
    if (targets.empty())
        return false;
    callback(targets);
    return true;
}

void ClipProcess::openNormalizeTo(juce::Rectangle<int> screenArea, juce::Component& surface,
                                  std::function<void()> apply) {
    if (!showNormalizePanel)
        return;
    const double level = normalizeLevel ? normalizeLevel() : synth::kNormalizeTargetDb;
    showNormalizePanel(level, screenArea, surface, [this, apply = std::move(apply)](double picked) {
        if (setNormalizeLevel)
            setNormalizeLevel(picked);
        apply();
    });
}

// Points the panel at the first of the clips that shows, else at the lanes.
bool ClipProcess::openNormalizeToFor(const std::vector<synth::ClipId>& ids) {
    const auto targets = processable(ids);
    if (!onNormalize || !showNormalizePanel || targets.empty())
        return false;
    auto area = lane_.getClipRect(targets.front()).getIntersection(lane_.getLocalBounds());
    if (area.isEmpty())
        area = lane_.getLocalBounds();
    openNormalizeTo(lane_.localAreaToGlobal(area), lane_, [this, targets] { run(false, targets); });
    return true;
}

bool ClipProcess::openNormalizeToSelected() { return openNormalizeToFor(lane_.selection_.getSelected()); }

bool ClipProcess::reverseSelected() { return run(true, lane_.selection_.getSelected()); }
bool ClipProcess::normalizeSelected() { return run(false, lane_.selection_.getSelected()); }

// A change to every clip that can take one, as one undo step: `absolute` sets `value`, else adds it to each clip's own.
// False when no clip can take one (the key falls through); true, with no undo step, when none would end up different.
bool ClipProcess::applyPitch(const std::vector<synth::ClipId>& ids, double value, bool absolute) {
    auto* doc = lane_.doc_;
    if (doc == nullptr)
        return false;
    std::vector<std::pair<synth::ClipId, double>> changes;
    const auto targets = processable(ids);
    for (const auto id : targets) {
        const double now = doc->getClip(id)->pitchSemitones;
        const double next = synth::clampedClipPitch(absolute ? value : now + value);
        if (synth::clipPitchCents(next) != synth::clipPitchCents(now))
            changes.emplace_back(id, next);
    }
    if (targets.empty())
        return false;
    if (changes.empty())
        return true; // at the end of the range: the key is spent, with no empty undo step
    const auto mutate = [doc, changes] {
        for (const auto& [id, pitch] : changes)
            doc->setClipPitchSemitones(id, pitch);
    };
    if (auto* undo = lane_.getUndoManager(); undo != nullptr)
        undo->recordTimelineChange(*doc, mutate);
    else
        mutate();
    return true;
}

bool ClipProcess::nudgePitch(const std::vector<synth::ClipId>& ids, double delta) {
    return applyPitch(ids, delta, false);
}
bool ClipProcess::setPitch(const std::vector<synth::ClipId>& ids, double semitones) {
    return applyPitch(ids, semitones, true);
}
bool ClipProcess::nudgePitchSelected(double delta) { return nudgePitch(lane_.selection_.getSelected(), delta); }
bool ClipProcess::resetPitchSelected() { return setPitch(lane_.selection_.getSelected(), 0.0); }

// Up, Down and Reset for the clip menu, greyed (never hidden) with nothing to act on; Up and Down show their keys.
void ClipProcess::addPitchMenuItems(juce::PopupMenu& menu, const std::vector<synth::ClipId>& ids) {
    const auto targets = processable(ids);
    const auto* doc = lane_.doc_;
    const bool shifted = std::any_of(targets.begin(), targets.end(),
                                     [doc](synth::ClipId id) { return doc->getClip(id)->pitchSemitones != 0.0; });
    const auto add = [&](const char* text, const char* actionId, const juce::KeyPress& fallback, bool enabled,
                         std::function<void()> action) {
        juce::PopupMenu::Item item(text);
        item.setEnabled(enabled);
        if (actionId != nullptr) {
            const auto bound = lane_.shortcuts_ != nullptr ? lane_.shortcuts_->getBinding(actionId) : fallback;
            if (bound.isValid())
                item.shortcutKeyDescription = bound.getTextDescriptionWithIcons();
        }
        item.action = std::move(action);
        menu.addItem(item);
    };
    const bool any = !targets.empty();
    add("Pitch up a semitone", kPitchUpActionId, kPitchUpFallback, any,
        [this, ids] { nudgePitch(ids, kPitchKeyStepSemitones); });
    add("Pitch down a semitone", kPitchDownActionId, kPitchDownFallback, any,
        [this, ids] { nudgePitch(ids, -kPitchKeyStepSemitones); });
    add("Reset pitch", nullptr, {}, shifted, [this, ids] { setPitch(ids, 0.0); });
}

// Greyed, not hidden, when nothing among the clips can be processed (a frozen track), so the items never move.
void ClipProcess::addMenuItems(juce::PopupMenu& menu, synth::ClipId clicked) {
    const auto ids = lane_.clipsForMenuAction(clicked);
    if (!onReverse && !onNormalize) {
        menu.addSeparator();
        addPitchMenuItems(menu, ids);
        return;
    }
    const bool canRun = !processable(ids).empty();
    menu.addSeparator();
    const auto add = [&](const char* text, const char* actionId, const juce::KeyPress& fallback, bool reverse) {
        juce::PopupMenu::Item item(text);
        item.setEnabled(canRun);
        const auto bound = lane_.shortcuts_ != nullptr ? lane_.shortcuts_->getBinding(actionId) : fallback;
        if (bound.isValid())
            item.shortcutKeyDescription = bound.getTextDescriptionWithIcons();
        item.action = [this, ids, reverse] { run(reverse, ids); };
        menu.addItem(item);
    };
    if (onReverse)
        add("Reverse", kReverseActionId, kReverseFallback, true);
    if (onNormalize) {
        add("Normalize", kNormalizeActionId, kNormalizeFallback, false);
        juce::PopupMenu::Item to("Normalize to...");
        to.setEnabled(canRun);
        if (lane_.shortcuts_ != nullptr && lane_.shortcuts_->getBinding(kNormalizeToActionId).isValid())
            to.shortcutKeyDescription =
                lane_.shortcuts_->getBinding(kNormalizeToActionId).getTextDescriptionWithIcons();
        to.action = [this, ids] { openNormalizeToFor(ids); };
        menu.addItem(to);
    }
    addPitchMenuItems(menu, ids);
}

// The keys act on the selected clips; false, so the key falls through, when none of them is an audio clip.
bool ClipProcess::handleKey(const juce::KeyPress& key) {
    if (lane_.matchesClipAction(key, kReverseActionId, kReverseFallback))
        return reverseSelected();
    if (lane_.matchesClipAction(key, kNormalizeActionId, kNormalizeFallback))
        return normalizeSelected();
    if (lane_.matchesClipAction(key, kNormalizeToActionId, {}))
        return openNormalizeToSelected();
    if (lane_.matchesClipAction(key, kPitchUpActionId, kPitchUpFallback))
        return nudgePitchSelected(kPitchKeyStepSemitones);
    if (lane_.matchesClipAction(key, kPitchDownActionId, kPitchDownFallback))
        return nudgePitchSelected(-kPitchKeyStepSemitones);
    return false;
}

std::optional<double> ClipProcess::zeroCrossingNear(const juce::String& assetRef, double seconds, double fromSeconds,
                                                    double toSeconds) {
    if (assetRef != rateRef_ || rate_ <= 0.0) {
        rateRef_ = assetRef;
        rate_ = lane_.assetSampleRateResolver_ ? lane_.assetSampleRateResolver_(assetRef) : 0.0;
    }
    if (rate_ <= 0.0 || !lane_.sampleCache_->canRead(assetRef))
        return std::nullopt;
    const auto target = (std::int64_t)std::llround(seconds * rate_);
    const int radius = (int)std::llround(kZeroWindowSeconds * rate_);
    // One sample before the window too: a crossing is told from the sample before it.
    const std::int64_t first = std::max<std::int64_t>(0, target - radius - 1);
    const std::int64_t start = first / kZeroReadChunk * kZeroReadChunk;
    const std::int64_t end = ((target + radius + 1) / kZeroReadChunk + 1) * kZeroReadChunk;
    std::int64_t blockStart = 0;
    const auto* block = lane_.sampleCache_->find(assetRef, start, (int)(end - start), blockStart);
    if (block == nullptr)
        return std::nullopt;
    const auto local = [blockStart](double sample) { return (int)((std::int64_t)sample - blockStart); };
    const auto found = synth::nearestZeroCrossing(*block, (int)(target - blockStart), radius,
                                                  local(std::ceil(fromSeconds * rate_ - 1.0e-6)),
                                                  local(std::floor(toSeconds * rate_ + 1.0e-6)));
    if (!found)
        return std::nullopt;
    return (double)(blockStart + *found) / rate_;
}

void ClipProcess::sync() {
    if (lane_.doc_ != nullptr)
        morph_.sync(*lane_.doc_, [this](const synth::Clip& clip) {
            return std::abs(lane_.handles_->valuesFor(clip).gainDb - clip.gainDb) >
                   1.0e-4; // an undo's glide, or a drag in hand
        });
}

// While a Reverse, Normalize or relink (or its undo) fades, the old shape is drawn over the new one at the fade's
// strength, each in its own layer so the two never add up.
// The part of the asset an audio clip shows as drawn: the live edge drag's preview, and, while a trimmed left edge
// glides to it (a snapped drag step, an undo or redo), the window that keeps the waveform still under the edge.
synth::Clip ClipProcess::drawnWindow(const synth::Clip& clip, juce::Rectangle<int> rect,
                                     juce::Rectangle<int> restingRect, double& playRate) const {
    synth::Clip look = clip;
    playRate = 1.0;
    // Under a tempo change the picture depends on where the clip sits, so a move is drawn from where it will land.
    if (lane_.dragMode_ == TimelineClipLaneArea::DragMode::Move && lane_.songTempo().varies()) {
        const auto geometry = lane_.effectiveGeometryFor(clip);
        look.startBeat = geometry.start;
        look.lengthBeats = geometry.length;
    }
    if (const auto preview = lane_.resizePreviewFor(clip)) {
        look.startBeat = preview->startBeat;
        look.lengthBeats = preview->lengthBeats;
        look.sourceStartSeconds = preview->sourceStartSeconds;
    }
    // A stretch keeps the part of the file and plays it over the new span: what the drop will sound like.
    const bool resizing = lane_.dragMode_ == TimelineClipLaneArea::DragMode::ResizeLeft ||
                          lane_.dragMode_ == TimelineClipLaneArea::DragMode::ResizeRight;
    if (resizing && lane_.activeClip_ == clip.id && lane_.dragSizingMode() == synth::ClipSizingMode::Stretch &&
        clip.lengthBeats > 0.0) {
        if (clip.sourceBpm > 0.0) {
            look.sourceBpm *= look.lengthBeats / clip.lengthBeats;
        } else {
            const auto song = lane_.songTempo();
            const double before =
                synth::clipSecondsBetween(clip, clip.startBeat, clip.startBeat + clip.lengthBeats, song);
            const double after =
                synth::clipSecondsBetween(clip, look.startBeat, look.startBeat + look.lengthBeats, song);
            if (before > 0.0 && after > 0.0)
                playRate = before / after;
        }
    }
    const bool trimDrag = lane_.dragMode_ == TimelineClipLaneArea::DragMode::ResizeLeft &&
                          lane_.activeClip_ == clip.id && lane_.dragSizingMode() == synth::ClipSizingMode::Trim;
    const double ppb = lane_.viewState_.pixelsPerBeat;
    if (rect == restingRect || !(ppb > 0.0) || !(trimDrag || morph_.isTrimmed(clip.id)))
        return look;
    const double beats = (double)(rect.getX() - restingRect.getX()) / ppb;
    look.sourceStartSeconds +=
        synth::clipSecondsBetween(look, look.startBeat, look.startBeat + beats, lane_.songTempo());
    look.startBeat += beats;
    look.lengthBeats = (double)rect.getWidth() / ppb;
    return look;
}

void ClipProcess::paintPitchTag(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> rect) {
    if (clip.assetRef.isEmpty())
        return;
    const auto paintTag = [&](double semitones, float alpha) {
        if (synth::clipPitchCents(semitones) == 0 || alpha <= 0.0f)
            return;
        const auto tag = synth::clipPitchText(semitones);
        const int width = (int)std::ceil(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), tag)) + 2;
        const auto bounds = ClipFadeGainHandles::pitchTagBounds(rect, width);
        if (bounds.isEmpty())
            return;
        juce::Graphics::ScopedSaveState state(g);
        g.beginTransparencyLayer(alpha);
        g.drawText(tag, bounds, juce::Justification::bottomRight, false);
        g.endTransparencyLayer();
    };
    const auto* from = morph_.from(clip.id);
    if (from == nullptr || from->pitchSemitones == clip.pitchSemitones) {
        paintTag(clip.pitchSemitones, 1.0f);
        return;
    }
    const float old = juce::jlimit(0.0f, 1.0f, morph_.oldAmount());
    paintTag(from->pitchSemitones, old);
    paintTag(clip.pitchSemitones, 1.0f - old);
}

float ClipProcess::oldAmountForTest(synth::ClipId id) const {
    return morph_.from(id) != nullptr ? morph_.oldAmount() : 0.0f;
}

} // namespace synth::ui
