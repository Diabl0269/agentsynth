// ClipFadeGainHandlesPaint.cpp
//
// How the fades, the clip volume line, the fade handles and the curve dots are drawn on an audio clip. The fade is
// drawn with synth::fadeCurveGain, the curve the audio engine plays (and, where two clips overlap, the crossfade the
// snapshot builds by the same synth::raisedFades rule), so the picture and the sound read the same numbers.

#include "ClipFadeGainHandles.h"
#include "Timeline/AudioClipEdgeDeclick.h"
#include "Timeline/TakeComp.h"
#include "TimelineClipLaneArea.h"
#include "Transport/TransportService.h"

#include "Timeline/FadeCurve.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kShadeAlpha = 0.38f;
constexpr float kFadeLineAlpha = 0.85f;
constexpr float kReadoutFontHeight = 11.0f;
constexpr float kGainBandAlpha = 0.14f;
} // namespace

void ClipFadeGainHandles::beginPaint() {
    crossfades_.clear();
    syncShown();
}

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
    for (const auto id : shownClips()) {
        rects = rectsFor(*clipWithHandles(id), host_.drawnClipRect(id));
        if (rects.shown)
            break;
    }
    // The gain anchor lies over the volume line's centre: a handle's width, the grab band's height.
    const auto gainAnchor =
        rects.shown
            ? juce::Rectangle<int>(size_, rects.gain.getHeight()).withCentre({rects.gain.getCentreX(), rects.gainLineY})
            : juce::Rectangle<int>();
    const juce::Rectangle<int>* targets[] = {&rects.fadeIn, &rects.fadeOut, &gainAnchor, &rects.curveIn,
                                             &rects.curveOut};
    for (std::size_t i = 0; i < anchors_.size(); ++i) {
        if (anchors_[i] == nullptr)
            continue;
        const bool visible = rects.shown && !targets[i]->isEmpty(); // a curve dot shows only on a long enough fade
        if (anchors_[i]->getBounds() != *targets[i])
            anchors_[i]->setBounds(*targets[i]);
        if (anchors_[i]->isVisible() != visible)
            anchors_[i]->setVisible(visible);
    }
}

// The crossfade each clip of a row takes part in, as fades alone (their own ones left out), built once per row
// per paint.
const std::vector<synth::CrossfadeFades>& ClipFadeGainHandles::crossfadeOf(const std::vector<synth::Clip>& row) {
    auto found = crossfades_.find(row.data());
    if (found != crossfades_.end())
        return found->second;
    std::vector<synth::CrossfadeSpan> spans;
    for (const auto& clip : row)
        spans.push_back({clip.startBeat, clip.lengthBeats, !clip.muted && !clip.assetRef.isEmpty()});
    return crossfades_.emplace(row.data(), synth::crossfadedFades(spans, {})).first->second;
}

double ClipFadeGainHandles::applyWaveformGain(juce::Graphics& g, const synth::Clip& clip,
                                              juce::Rectangle<int> clipRect) const {
    const double db = valuesFor(clip).gainDb;
    g.reduceClipRegion(clipRect.reduced(1));
    if (db < 0.0)
        g.addTransform(
            juce::AffineTransform::scale(1.0f, (float)std::pow(10.0, db / 20.0), 0.0f, (float)clipRect.getCentreY()));
    return db;
}

namespace {
constexpr double kCurveSegmentPx = 3.0; // a bent fade is drawn as straight pieces this long

// A fade's shade and line: silent (bottom) at `silentX`, full (top) at `fullX`, bent by `curve` with
// synth::fadeCurveGain, the function playback uses. Only the part inside `shown` is built, worked out in double, so a
// long fade on a clip zoomed to single samples stays exact; a straight fade is one line, as it always was.
void paintFadeRamp(juce::Graphics& g, juce::Rectangle<int> shown, double silentX, double fullX, double curve) {
    const double left = std::max(std::min(silentX, fullX), (double)shown.getX());
    const double right = std::min(std::max(silentX, fullX), (double)shown.getRight());
    if (right <= left)
        return;
    const double top = shown.getY();
    const double bottom = shown.getBottom();
    const auto yAt = [&](double x) {
        return (float)(bottom - synth::fadeCurveGain((x - silentX) / (fullX - silentX), curve) * (bottom - top));
    };
    const int pieces = curve == 0.0 ? 1 : std::max(1, (int)std::ceil((right - left) / kCurveSegmentPx));
    juce::Path line;
    line.startNewSubPath((float)left, yAt(left));
    for (int i = 1; i <= pieces; ++i) {
        const double x = left + (right - left) * (double)i / (double)pieces;
        line.lineTo((float)x, yAt(x));
    }
    juce::Path shade(line);
    shade.lineTo((float)right, (float)top);
    shade.lineTo((float)left, (float)top);
    shade.closeSubPath();
    g.setColour(juce::Colours::black.withAlpha(kShadeAlpha));
    g.fillPath(shade);
    g.setColour(juce::Colours::white.withAlpha(kFadeLineAlpha));
    g.strokePath(line, juce::PathStrokeType(1.2f));
}

// A curve dot: the handles' dark fill and accent ring, round; brighter while it is held.
void paintCurveDot(juce::Graphics& g, juce::Rectangle<int> dot, juce::Colour ring, bool held) {
    if (dot.isEmpty() || !dot.intersects(g.getClipBounds()))
        return;
    const auto r = dot.toFloat();
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(r);
    g.setColour(held ? ring.brighter(0.3f) : ring);
    g.drawEllipse(r.reduced(0.6f), 1.2f);
    g.fillEllipse(r.withSizeKeepingCentre(r.getWidth() * 0.3f, r.getHeight() * 0.3f));
}
} // namespace

synth::CrossfadeFades ClipFadeGainHandles::playedFades(const synth::Clip& clip, const synth::Track& track) {
    const auto values = valuesFor(clip);
    // What plays: the clip's own fade, raised where a crossfade meets it (the crossfaded side plays straight).
    auto played =
        synth::CrossfadeFades{values.fadeInBeats, values.fadeOutBeats, values.fadeInCurve, values.fadeOutCurve};
    const auto& row = synth::rowClipsOf(track, clip);
    const auto mine = std::find_if(row.begin(), row.end(), [&](const auto& other) { return other.id == clip.id; });
    if (mine != row.end()) {
        const auto index = (std::size_t)(mine - row.begin());
        const auto& cross = crossfadeOf(row);
        if (index < cross.size())
            played = synth::raisedFades(played, cross[index].fadeInBeats, cross[index].fadeOutBeats);
    }

    // An edge with no fade may still ramp by itself (AudioClipEdgeDeclick.h); the handles stay on the stored fades.
    const auto ramps = host_.edgeRamps(track, clip);
    // They are straight, whatever curve the clip keeps for a fade it does not have.
    if (!(played.fadeInBeats > 0.0)) {
        played.fadeInBeats = ramps.inBeats;
        played.fadeInCurve = 0.0;
    }
    if (!(played.fadeOutBeats > 0.0)) {
        played.fadeOutBeats = ramps.outBeats;
        played.fadeOutCurve = 0.0;
    }
    return played;
}

synth::Clip ClipFadeGainHandles::asPlayed(synth::Clip look, const synth::Clip& clip, const synth::Track& track,
                                          juce::Rectangle<int> clipRect) {
    look.gainDb = valuesFor(look).gainDb;
    const auto played = playedFades(clip, track);
    const double lookBeatsPerBeat =
        look.lengthBeats * host_.pixelsPerBeat() / (double)std::max(1, clipRect.reduced(1).getWidth());
    look.fadeInBeats = played.fadeInBeats * lookBeatsPerBeat;
    look.fadeOutBeats = played.fadeOutBeats * lookBeatsPerBeat;
    look.fadeInCurve = played.fadeInCurve;
    look.fadeOutCurve = played.fadeOutCurve;
    return look;
}

void ClipFadeGainHandles::paintOver(juce::Graphics& g, const synth::Clip& clip, const synth::Track& track,
                                    juce::Rectangle<int> clipRect) {
    if (clip.assetRef.isEmpty() || clipRect.getWidth() < 4 || track.freeze.active())
        return; // a frozen track's clips show no handles
    const auto played = playedFades(clip, track);
    const double ppb = host_.pixelsPerBeat();
    {
        const auto body = clipRect.reduced(1);
        const double inWidth = std::min(played.fadeInBeats * ppb, (double)body.getWidth());
        const double outWidth = std::min(played.fadeOutBeats * ppb, (double)body.getWidth());
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(body);
        const auto shown = paintableRect(body, g.getClipBounds());
        if (inWidth >= 1.0)
            paintFadeRamp(g, shown, (double)body.getX(), (double)body.getX() + inWidth, played.fadeInCurve);
        if (outWidth >= 1.0)
            paintFadeRamp(g, shown, (double)body.getRight(), (double)body.getRight() - outWidth, played.fadeOutCurve);
    }

    const auto rects = rectsFor(clip, clipRect);
    if (!rects.shown)
        return;
    if (const float amount = shownAmount(clip.id); amount > 0.0f)
        paintHandles(g, clip, clipRect, rects, amount);
}

void ClipFadeGainHandles::paintHeldReadout(juce::Graphics& g) const {
    const auto* clip = active_ != Handle::None ? clipWithHandles(clip_) : nullptr;
    if (clip == nullptr)
        return;
    const auto clipRect = host_.drawnClipRect(clip_);
    if (const auto rects = rectsFor(*clip, clipRect); rects.shown)
        paintReadout(g, clipRect, rects);
}

// The volume line, the two fade handles and the curve dots, `amount` of the way in: one picture faded as a whole, so
// overlapping parts never show through each other.
void ClipFadeGainHandles::paintHandles(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> clipRect,
                                       const Rects& rects, float amount) const {
    juce::Graphics::ScopedSaveState state(g);
    if (!g.reduceClipRegion(clipRect))
        return; // none of the clip is being painted
    if (amount < 1.0f)
        g.beginTransparencyLayer(amount);
    const auto accent = synth::theme::themeOf(host_.surface()).colors.accent;
    const bool held = active_ != Handle::None && clip.id == clip_;
    paintVolumeLine(g, clipRect, rects, held && active_ == Handle::Gain ? accent.brighter(0.5f) : accent.brighter(0.2f),
                    bandAmount(clip.id));
    const auto bright = accent.brighter(0.3f);
    for (const auto* r : {&rects.fadeIn, &rects.fadeOut}) {
        if (!r->intersects(g.getClipBounds()))
            continue; // a handle far off screen at full zoom is not worth a path
        auto handle = r->toFloat();
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(handle, 2.0f);
        g.setColour(bright);
        g.drawRoundedRectangle(handle.reduced(0.5f), 2.0f, 1.2f);
        // A fade handle carries a small ramp.
        auto glyph = handle.reduced(2.5f);
        if (r == &rects.fadeIn)
            g.drawLine(glyph.getX(), glyph.getBottom(), glyph.getRight(), glyph.getY(), 1.2f);
        else
            g.drawLine(glyph.getX(), glyph.getY(), glyph.getRight(), glyph.getBottom(), 1.2f);
    }
    paintCurveDot(g, rects.curveIn, bright, held && active_ == Handle::CurveIn);
    paintCurveDot(g, rects.curveOut, bright, held && active_ == Handle::CurveOut);
    if (amount < 1.0f)
        g.endTransparencyLayer();
}

// The clip volume line: a faint accent band on a selected clip (`band` of the way in; it says how wide the grab zone
// is), then the 2 px line across the whole visible clip in `line`.
void ClipFadeGainHandles::paintVolumeLine(juce::Graphics& g, juce::Rectangle<int> clipRect, const Rects& rects,
                                          juce::Colour line, float band) const {
    const auto body = clipRect.reduced(1);
    if (!body.intersects(g.getClipBounds()))
        return;
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(body);
    const float x = (float)body.getX();
    const float width = (float)body.getWidth();
    const float lineY = (float)rects.gainLineY;
    // A short clip has no wide grab zone, so no band; it eases in over the next 8 px so a row being resized never pops.
    band *= juce::jlimit(0.0f, 1.0f, (float)(clipRect.getHeight() - kMinWideBandClipHeight + 1) / 8.0f);
    g.setColour(synth::theme::themeOf(host_.surface()).colors.accent.withAlpha(kGainBandAlpha * band));
    g.fillRect(x, lineY - (float)kGainBandHeight * 0.5f, width, (float)kGainBandHeight);
    g.setColour(line);
    g.fillRect(x, lineY - (float)kGainLineThickness * 0.5f, width, (float)kGainLineThickness);
}

// The value while a handle is held: a fade's under its handle, the volume's beside the pointer.
// The pill sits beside the pointer (a volume line or curve dot drag) or under the handle (a fade drag), and never
// under the arrow cursor: right of it, past the clip's edge when the clip is too narrow to hold it on either side.
juce::Rectangle<int> ClipFadeGainHandles::readoutBounds(juce::Rectangle<int> clipRect, const Rects& rects) const {
    const auto text = readout();
    const float fontHeight = kReadoutFontHeight * std::max(1.0f, (float)size_ / (float)kHandleSize);
    const juce::Font font{juce::FontOptions(fontHeight)};
    const int width = (int)std::ceil(juce::GlyphArrangement::getStringWidth(font, text)) + 8;
    const int height = (int)fontHeight + 4;
    juce::Rectangle<int> pill;
    bool besidePointer = false;
    if (active_ == Handle::Gain || isCurve(active_)) {
        const int gap = 14; // clear of the cursor
        const bool fitsRight = pointer_.x + gap + width <= clipRect.getRight() - 2;
        const bool fitsLeft = pointer_.x - gap - width >= clipRect.getX() + 2;
        besidePointer = !fitsRight && !fitsLeft;
        pill = juce::Rectangle<int>(width, height)
                   .withPosition(fitsRight || besidePointer ? pointer_.x + gap : pointer_.x - gap - width,
                                 pointer_.y - height / 2);
        pill = pill.withY(juce::jlimit(clipRect.getY() + 1,
                                       std::max(clipRect.getY() + 1, clipRect.getBottom() - height - 1), pill.getY()));
    } else {
        const auto& anchor = active_ == Handle::FadeIn ? rects.fadeIn : rects.fadeOut;
        pill =
            juce::Rectangle<int>(width, height).withCentre({anchor.getCentreX(), anchor.getBottom() + (int)fontHeight});
        const int belowCursor = pointer_.y + 18; // the arrow cursor's height: the pill never sits under the pointer
        if (pill.getY() < belowCursor)
            pill.setY(belowCursor);
    }
    if (!besidePointer)
        pill = pill.withX(juce::jlimit(clipRect.getX() + 2,
                                       std::max(clipRect.getX() + 2, clipRect.getRight() - width - 2), pill.getX()));
    return pill;
}

void ClipFadeGainHandles::paintReadout(juce::Graphics& g, juce::Rectangle<int> clipRect, const Rects& rects) const {
    const auto text = readout();
    const float fontHeight = kReadoutFontHeight * std::max(1.0f, (float)size_ / (float)kHandleSize);
    const juce::Font font{juce::FontOptions(fontHeight)};
    const auto pill = readoutBounds(clipRect, rects);
    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.fillRoundedRectangle(pill.toFloat(), 3.0f);
    g.setColour(juce::Colours::white);
    g.setFont(font);
    g.drawText(text, pill, juce::Justification::centred, false);
}

// The same plan and rule playback uses, over the stored clips of the clip's own row.
synth::ClipEdgeRamps TimelineClipLaneArea::clipEdgeRamps(const synth::Track& track, const synth::Clip& clip) {
    if (clip.muted || clip.assetRef.isEmpty())
        return {};
    const auto& row = synth::rowClipsOf(track, clip);
    std::vector<synth::CrossfadeSpan> spans;
    std::vector<synth::CrossfadeFades> own;
    for (const auto& other : row) {
        spans.push_back({other.startBeat, other.lengthBeats, !other.muted && !other.assetRef.isEmpty()});
        own.push_back({other.fadeInBeats, other.fadeOutBeats});
    }
    const auto fades = synth::crossfadedFades(spans, own);
    std::vector<synth::TimelineSnapshot::AudioClipInfo> infos;
    std::size_t mine = 0;
    for (std::size_t i = 0; i < row.size(); ++i) {
        const auto& other = row[i];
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
