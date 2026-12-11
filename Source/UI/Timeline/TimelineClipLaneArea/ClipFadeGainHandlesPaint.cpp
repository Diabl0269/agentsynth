// ClipFadeGainHandlesPaint.cpp
//
// How the fades, the gain and the handles are drawn on an audio clip. The fade is drawn with the linear ramp the audio
// engine plays (and, where two clips overlap, the crossfade the snapshot builds from the same synth::crossfadedFades),
// so the picture and the sound read the same numbers.

#include "ClipFadeGainHandles.h"
#include "TimelineClipLaneArea.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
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
    const char* ids[] = {"clipHandleFadeIn", "clipHandleFadeOut", "clipHandleGain"};
    for (std::size_t i = 0; i < anchors_.size(); ++i) {
        anchors_[i] = std::make_unique<juce::Component>(ids[i]);
        anchors_[i]->setComponentID(ids[i]);
        anchors_[i]->setInterceptsMouseClicks(false, false);
        anchors_[i]->setAccessible(false);
        lane_.addChildComponent(*anchors_[i]);
    }
}

// Called at the end of the lane's paint: moves each anchor onto its handle, or hides it when no handle shows.
void ClipFadeGainHandles::syncAnchors() {
    Rects rects;
    if (lane_.doc_ != nullptr)
        for (const auto id : lane_.selection_.getSelected())
            if (const auto* clip = lane_.doc_->getClip(id); clip != nullptr && !clip->assetRef.isEmpty()) {
                rects = rectsFor(*clip, lane_.drawnClipRect(id, lane_.getClipRect(id)));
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

void ClipFadeGainHandles::applyWaveformGain(juce::Graphics& g, const synth::Clip& clip,
                                            juce::Rectangle<int> clipRect) const {
    const double db = valuesFor(clip).gainDb;
    g.reduceClipRegion(clipRect.reduced(1));
    if (db != 0.0)
        g.addTransform(
            juce::AffineTransform::scale(1.0f, (float)std::pow(10.0, db / 20.0), 0.0f, (float)clipRect.getCentreY()));
}

void ClipFadeGainHandles::paintOver(juce::Graphics& g, const synth::Clip& clip, const synth::Track& track,
                                    juce::Rectangle<int> clipRect, bool selected) {
    if (clip.assetRef.isEmpty() || clipRect.getWidth() < 4)
        return;
    const auto values = valuesFor(clip);
    const double ppb = lane_.viewState_.pixelsPerBeat;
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

    const auto body = clipRect.reduced(1).toFloat();
    const float top = body.getY();
    const float bottom = body.getBottom();
    const float inWidth = std::min((float)(fadeIn * ppb), body.getWidth());
    const float outWidth = std::min((float)(fadeOut * ppb), body.getWidth());
    const auto ink = juce::Colours::white.withAlpha(kFadeLineAlpha);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(clipRect.reduced(1));
        if (inWidth >= 1.0f) {
            juce::Path shade;
            shade.addTriangle(body.getX(), top, body.getX() + inWidth, top, body.getX(), bottom);
            g.setColour(juce::Colours::black.withAlpha(kShadeAlpha));
            g.fillPath(shade);
            g.setColour(ink);
            g.drawLine(body.getX(), bottom, body.getX() + inWidth, top, 1.2f);
        }
        if (outWidth >= 1.0f) {
            juce::Path shade;
            shade.addTriangle(body.getRight() - outWidth, top, body.getRight(), top, body.getRight(), bottom);
            g.setColour(juce::Colours::black.withAlpha(kShadeAlpha));
            g.fillPath(shade);
            g.setColour(ink);
            g.drawLine(body.getRight() - outWidth, top, body.getRight(), bottom, 1.2f);
        }
    }

    const auto rects = rectsFor(clip, clipRect);
    if (selected && rects.shown) {
        const auto accent = synth::theme::themeOf(lane_).colors.accent;
        const auto bright = accent.brighter(0.3f);
        for (const auto* r : {&rects.fadeIn, &rects.fadeOut, &rects.gain}) {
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
        const juce::Font font{juce::FontOptions(kReadoutFontHeight)};
        const int width = (int)std::ceil(juce::GlyphArrangement::getStringWidth(font, text)) + 8;
        const auto& anchor = active_ == Handle::FadeIn    ? rects.fadeIn
                             : active_ == Handle::FadeOut ? rects.fadeOut
                                                          : rects.gain;
        auto pill = juce::Rectangle<int>(width, (int)kReadoutFontHeight + 4)
                        .withCentre({anchor.getCentreX(), anchor.getBottom() + 11});
        pill = pill.withX(juce::jlimit(clipRect.getX() + 2,
                                       std::max(clipRect.getX() + 2, clipRect.getRight() - width - 2), pill.getX()));
        g.setColour(juce::Colours::black.withAlpha(0.7f));
        g.fillRoundedRectangle(pill.toFloat(), 3.0f);
        g.setColour(juce::Colours::white);
        g.setFont(font);
        g.drawText(text, pill, juce::Justification::centred, false);
    }
}

} // namespace synth::ui
