// ClipFadeGainHandlesPaint.cpp
//
// How the fades, the gain and the handles are drawn on an audio clip. The fade is drawn with the linear ramp the audio
// engine plays (and, where two clips overlap, the crossfade the snapshot builds from the same synth::crossfadedFades),
// so the picture and the sound read the same numbers.

#include "ClipFadeGainHandles.h"
#include "Timeline/AudioClipEdgeDeclick.h"
#include "TimelineClipLaneArea.h"
#include "Transport/TransportService.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kShadeAlpha = 0.38f;
constexpr float kFadeLineAlpha = 0.85f;
constexpr float kReadoutFontHeight = 11.0f;
} // namespace

void ClipFadeGainHandles::beginPaint() { crossfades_.clear(); }

void ClipFadeGainHandles::addAnchors() {
    for (std::size_t i = 0; i < anchors_.size(); ++i) {
        anchors_[i] = std::make_unique<juce::Component>(anchorIds_[i]);
        anchors_[i]->setComponentID(anchorIds_[i]);
        anchors_[i]->setInterceptsMouseClicks(false, false);
        anchors_[i]->setAccessible(false);
        host_.surface().addChildComponent(*anchors_[i]);
    }
}

// Called at the end of the surface's paint: moves each anchor onto its handle, or hides it when no handle shows.
void ClipFadeGainHandles::syncAnchors() {
    Rects rects;
    for (const auto id : host_.clipsWithHandles())
        if (const auto* clip = clipWithHandles(id); clip != nullptr) {
            rects = rectsFor(*clip, host_.drawnClipRect(id));
            if (rects.shown)
                break;
        }
    const juce::Rectangle<int>* targets[] = {&rects.fadeIn, &rects.fadeOut, &rects.gain};
    for (std::size_t i = 0; i < anchors_.size(); ++i) {
        if (anchors_[i] == nullptr)
            continue;
        if (anchors_[i]->getBounds() != *targets[i])
            anchors_[i]->setBounds(*targets[i]);
        if (anchors_[i]->isVisible() != rects.shown)
            anchors_[i]->setVisible(rects.shown);
    }
}

// The crossfade each clip of the track takes part in, as fades alone (their own ones left out), built once per track
// per paint.
const std::vector<synth::CrossfadeFades>& ClipFadeGainHandles::crossfadeOf(const synth::Track& track) {
    auto found = crossfades_.find(track.id.value);
    if (found != crossfades_.end())
        return found->second;
    std::vector<synth::CrossfadeSpan> spans;
    for (const auto& clip : track.clips)
        spans.push_back({clip.startBeat, clip.lengthBeats, !clip.muted && !clip.assetRef.isEmpty()});
    return crossfades_.emplace(track.id.value, synth::crossfadedFades(spans, {})).first->second;
}

int ClipFadeGainHandles::nameInset(juce::Rectangle<int> clipRect, bool selected, const synth::Clip& clip) const {
    if (!selected || clip.assetRef.isEmpty() || !rectsFor(clip, clipRect).shown)
        return 0;
    return rectsFor(clip, clipRect).fadeIn.getRight() - clipRect.getX();
}

int ClipFadeGainHandles::labelRight(juce::Rectangle<int> clipRect, bool selected, const synth::Clip& clip) const {
    if (!selected || clip.assetRef.isEmpty() || !rectsFor(clip, clipRect).shown)
        return clipRect.getRight();
    const auto fadeOut = rectsFor(clip, clipRect).fadeOut;
    // A handle dragged well inside the clip is not at the label's end.
    return fadeOut.getRight() < clipRect.getRight() - size_ ? clipRect.getRight() : fadeOut.getX();
}

void ClipFadeGainHandles::applyWaveformGain(juce::Graphics& g, const synth::Clip& clip,
                                            juce::Rectangle<int> clipRect) const {
    const double db = valuesFor(clip).gainDb;
    g.reduceClipRegion(clipRect.reduced(1));
    if (db != 0.0)
        g.addTransform(
            juce::AffineTransform::scale(1.0f, (float)std::pow(10.0, db / 20.0), 0.0f, (float)clipRect.getCentreY()));
}

namespace {
// A fade's shade and line: silent (bottom) at `silentX`, full (top) at `fullX`. Only the part inside `shown` is built,
// worked out in double, so a long fade on a clip zoomed to single samples stays exact.
void paintFadeRamp(juce::Graphics& g, juce::Rectangle<int> shown, double silentX, double fullX) {
    const double left = std::max(std::min(silentX, fullX), (double)shown.getX());
    const double right = std::min(std::max(silentX, fullX), (double)shown.getRight());
    if (right <= left)
        return;
    const double top = shown.getY();
    const double bottom = shown.getBottom();
    const auto yAt = [&](double x) { return (float)(bottom - (x - silentX) / (fullX - silentX) * (bottom - top)); };
    juce::Path shade;
    shade.startNewSubPath((float)left, (float)top);
    shade.lineTo((float)right, (float)top);
    shade.lineTo((float)right, yAt(right));
    shade.lineTo((float)left, yAt(left));
    shade.closeSubPath();
    g.setColour(juce::Colours::black.withAlpha(kShadeAlpha));
    g.fillPath(shade);
    g.setColour(juce::Colours::white.withAlpha(kFadeLineAlpha));
    g.drawLine((float)left, yAt(left), (float)right, yAt(right), 1.2f);
}
} // namespace

void ClipFadeGainHandles::paintOver(juce::Graphics& g, const synth::Clip& clip, const synth::Track& track,
                                    juce::Rectangle<int> clipRect, bool selected) {
    if (clip.assetRef.isEmpty() || clipRect.getWidth() < 4 || track.freeze.active())
        return; // a frozen track's clips show no handles
    const auto values = valuesFor(clip);
    const double ppb = host_.pixelsPerBeat();
    // What plays: the clip's own fade, raised where a crossfade meets it.
    double fadeIn = values.fadeInBeats;
    double fadeOut = values.fadeOutBeats;
    const auto index = (std::size_t)(&clip - track.clips.data());
    if (index < track.clips.size()) {
        const auto& cross = crossfadeOf(track);
        if (index < cross.size()) {
            fadeIn = std::max(fadeIn, cross[index].fadeInBeats);
            fadeOut = std::max(fadeOut, cross[index].fadeOutBeats);
        }
    }

    // An edge with no fade may still ramp by itself (AudioClipEdgeDeclick.h); the handles stay on the stored fades.
    const auto ramps = host_.edgeRamps(track, clip);
    if (!(fadeIn > 0.0))
        fadeIn = ramps.inBeats;
    if (!(fadeOut > 0.0))
        fadeOut = ramps.outBeats;

    {
        const auto body = clipRect.reduced(1);
        const double inWidth = std::min(fadeIn * ppb, (double)body.getWidth());
        const double outWidth = std::min(fadeOut * ppb, (double)body.getWidth());
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(body);
        const auto shown = paintableRect(body, g.getClipBounds());
        if (inWidth >= 1.0)
            paintFadeRamp(g, shown, (double)body.getX(), (double)body.getX() + inWidth);
        if (outWidth >= 1.0)
            paintFadeRamp(g, shown, (double)body.getRight(), (double)body.getRight() - outWidth);
    }

    const auto rects = rectsFor(clip, clipRect);
    if (selected && rects.shown) {
        const auto accent = synth::theme::themeOf(host_.surface()).colors.accent;
        const auto bright = accent.brighter(0.3f);
        for (const auto* r : {&rects.fadeIn, &rects.fadeOut, &rects.gain}) {
            if (!r->intersects(g.getClipBounds()))
                continue; // a handle far off screen at full zoom is not worth a path
            const bool gain = r == &rects.gain;
            auto handle = r->toFloat();
            g.setColour(juce::Colours::black.withAlpha(0.55f));
            g.fillRoundedRectangle(handle, 2.0f);
            g.setColour(bright);
            g.drawRoundedRectangle(handle.reduced(0.5f), 2.0f, 1.2f);
            // A fade handle carries a small ramp, the gain handle a bar with an arrow either way.
            g.setColour(bright);
            auto glyph = handle.reduced(2.5f);
            if (gain) {
                g.drawLine(glyph.getX(), glyph.getCentreY(), glyph.getRight(), glyph.getCentreY(), 1.2f);
                g.drawLine(glyph.getCentreX(), glyph.getY(), glyph.getCentreX(), glyph.getBottom(), 1.2f);
            } else if (r == &rects.fadeIn) {
                g.drawLine(glyph.getX(), glyph.getBottom(), glyph.getRight(), glyph.getY(), 1.2f);
            } else {
                g.drawLine(glyph.getX(), glyph.getY(), glyph.getRight(), glyph.getBottom(), 1.2f);
            }
        }
    }

    // The value while a handle is held, under the handle it belongs to.
    if (active_ != Handle::None && clip.id == clip_ && rects.shown) {
        const auto text = readout();
        const float fontHeight = kReadoutFontHeight * std::max(1.0f, (float)size_ / (float)kHandleSize);
        const juce::Font font{juce::FontOptions(fontHeight)};
        const int width = (int)std::ceil(juce::GlyphArrangement::getStringWidth(font, text)) + 8;
        const auto& anchor = active_ == Handle::FadeIn    ? rects.fadeIn
                             : active_ == Handle::FadeOut ? rects.fadeOut
                                                          : rects.gain;
        auto pill = juce::Rectangle<int>(width, (int)fontHeight + 4)
                        .withCentre({anchor.getCentreX(), anchor.getBottom() + (int)fontHeight});
        pill = pill.withX(juce::jlimit(clipRect.getX() + 2,
                                       std::max(clipRect.getX() + 2, clipRect.getRight() - width - 2), pill.getX()));
        g.setColour(juce::Colours::black.withAlpha(0.7f));
        g.fillRoundedRectangle(pill.toFloat(), 3.0f);
        g.setColour(juce::Colours::white);
        g.setFont(font);
        g.drawText(text, pill, juce::Justification::centred, false);
    }
}

// The same plan and rule playback uses, over this track's stored clips.
synth::ClipEdgeRamps TimelineClipLaneArea::clipEdgeRamps(const synth::Track& track, const synth::Clip& clip) {
    if (clip.muted || clip.assetRef.isEmpty())
        return {};
    std::vector<synth::CrossfadeSpan> spans;
    std::vector<synth::CrossfadeFades> own;
    for (const auto& other : track.clips) {
        spans.push_back({other.startBeat, other.lengthBeats, !other.muted && !other.assetRef.isEmpty()});
        own.push_back({other.fadeInBeats, other.fadeOutBeats});
    }
    const auto fades = synth::crossfadedFades(spans, own);
    std::vector<synth::TimelineSnapshot::AudioClipInfo> infos;
    std::size_t mine = 0;
    for (std::size_t i = 0; i < track.clips.size(); ++i) {
        const auto& other = track.clips[i];
        if (!spans[i].active)
            continue;
        synth::TimelineSnapshot::AudioClipInfo info;
        info.startBeat = other.startBeat;
        info.lengthBeats = other.lengthBeats;
        other.assetRef.copyToUTF8(info.assetRef, sizeof(info.assetRef));
        info.gainLinear = (float)other.gainDb; // only compared between clips here
        info.fadeInBeats = fades[i].fadeInBeats;
        info.fadeOutBeats = fades[i].fadeOutBeats;
        info.sourceStartSeconds = other.sourceStartSeconds;
        info.sourceBpm = other.sourceBpm;
        info.pitchSemitones = other.pitchSemitones;
        if (other.id == clip.id)
            mine = infos.size();
        infos.push_back(info);
    }
    if (infos.empty())
        return {};
    synth::planClipEdges(infos.data(), (int)infos.size());
    constexpr double kAnyRate = 48000.0; // the rule is in seconds; any rate gives the same beats
    return synth::clipEdgeRamps(infos[mine], 60.0 / secondsPerBeat(), kAnyRate,
                                transport_ != nullptr ? &transport_->getTempoMap() : nullptr,
                                assetSeconds(clip.assetRef) * kAnyRate);
}

double TimelineClipLaneArea::assetSeconds(const juce::String& assetRef) {
    if (!assetSecondsResolver_)
        return 0.0;
    auto found = assetSecondsCache_.find(assetRef);
    if (found == assetSecondsCache_.end())
        found = assetSecondsCache_.emplace(assetRef, assetSecondsResolver_(assetRef)).first;
    return found->second;
}

void TimelineClipLaneArea::setAssetSecondsResolver(std::function<double(const juce::String&)> resolver) {
    assetSecondsResolver_ = std::move(resolver);
    invalidatePeaksCache();
}

} // namespace synth::ui
