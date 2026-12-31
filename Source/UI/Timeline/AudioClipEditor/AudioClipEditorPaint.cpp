// AudioClipEditorComponent: painting (header, the clip with its waveform, fades and handles, the playhead), the
// screen-reader text.

#include "AudioClipEditorComponent.h"

#include "AudioClipEditorCutFade.h"
#include "AudioClipEditorSelection.h"
#include "Timeline/ClipPitch.h"

#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/FocusRing.h"
#include "UI/ModuleViews/ModuleViewAccessibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kPlayheadLineWidth = 1.5f;
constexpr int kReadoutWidth = 320;

} // namespace

juce::String AudioClipEditorComponent::headerReadout() const {
    const auto* c = clip();
    if (c == nullptr)
        return {};
    const auto v = handles_->valuesFor(*c); // a live drag shows its values here too
    // A bent fade adds its curve: "fade in 2 beats (Curve +40%)".
    const auto bend = [](double curve) {
        return curve != 0.0 ? " (" + ClipFadeGainHandles::curveText(curve) + ")" : juce::String();
    };
    return "Gain " + ClipFadeGainHandles::gainText(v.gainDb) + ", " +
           ClipFadeGainHandles::fadeText("fade in", v.fadeInBeats) + bend(v.fadeInCurve) + ", " +
           ClipFadeGainHandles::fadeText("fade out", v.fadeOutBeats) + bend(v.fadeOutCurve);
}

juce::String AudioClipEditorComponent::getAccessibilityValueText() const {
    const auto* c = clip();
    if (c == nullptr)
        return {};
    const auto pitch =
        c->pitchSemitones != 0.0 ? ", pitch " + synth::clipPitchSpeech(c->pitchSemitones) : juce::String();
    const auto part = selectedPart();
    return c->name + ", " + headerReadout() + pitch +
           (part.has_value()
                ? ", selected beat " + juce::String(part->start + 1.0, 2) + " to " + juce::String(part->end + 1.0, 2)
                : juce::String());
}

void AudioClipEditorComponent::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.fillAll(theme.colors.bg1);
    const auto* c = clip();
    handles_->beginPaint();
    paintHeader(g, c);
    auto* d = doc();
    const auto* track = c != nullptr && d != nullptr ? d->getTrackForClip(clipId_) : nullptr;
    if (track != nullptr) {
        for (const auto id : pieces())
            if (const auto* stored = audiospan::clipIn(*track, id)) {
                paintPiece(g, *stored, *track, id == clipId_);
                cutFade_->notePaintedGain(id, handles_->valuesFor(*stored).gainDb);
            }
        cutFade_->notePaintedCurrent(clipId_);
        cutFade_->paint(g);
        paintSplitPreview(g);
        selection_->paint(g);
        // Round what is on screen of the current piece, so the ring shows however far it is zoomed.
        const auto shown = clipBodyBounds().expanded(1).getIntersection(getLocalBounds().reduced(1));
        if (!shown.isEmpty())
            paintFocusRing(g, shown.toFloat(), *this, 5.0f);
    }
    if (hasPlayhead_ && isOpen()) {
        const auto strip = playheadStrip();
        g.setColour(theme.colors.accent);
        g.fillRect(juce::Rectangle<float>((float)strip.getCentreX() - kPlayheadLineWidth * 0.5f, (float)strip.getY(),
                                          kPlayheadLineWidth, (float)strip.getHeight()));
    }
    handles_->paintHeldReadout(g);
    handles_->syncAnchors();
}

// The shared editor header: the back chip, the clip's name, and on the right what the handles are set to.
void AudioClipEditorComponent::paintHeader(juce::Graphics& g, const synth::Clip* c) {
    const auto& theme = synth::theme::themeOf(*this);
    g.setColour(theme.colors.surface);
    g.fillRect(0, 0, getWidth(), kToolbarHeight);
    g.setColour(theme.colors.border);
    g.drawHorizontalLine(kToolbarHeight - 1, 0.0f, (float)getWidth());
    if (c == nullptr)
        return;
    auto header = juce::Rectangle<int>(0, 0, getWidth(), kToolbarHeight);
    header.removeFromLeft(kClipsBackSlotWidth);
    const auto pitch = pitchSlot();
    header.setRight(std::min(header.getRight(), pitch.getX()));
    auto readout = header.removeFromRight(std::min(kReadoutWidth, header.getWidth() / 2)).reduced(6, 0);
    g.setColour(theme.colors.textMuted);
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value, juce::Font::plain));
    g.drawText("Pitch", pitch.withWidth(kPitchLabelWidth), juce::Justification::centredRight, false);
    paintClipEditorName(g, theme, header.withTrimmedLeft(3), c->name);
    g.setColour(theme.colors.textMuted);
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value, juce::Font::plain));
    g.drawText(headerReadout(), readout, juce::Justification::centredRight, true);
}

// One piece as the lane draws a clip (the current one as a selected clip), at the editor's size: its track colour, the
// waveform as tall as the gain makes it, then the fades and handles over it from the same code as the lane. Shapes are
// cut to what is painted: zoomed in, a piece can be millions of pixels wide.
void AudioClipEditorComponent::paintPiece(juce::Graphics& g, const synth::Clip& c, const synth::Track& track,
                                          bool current) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto rect = boundsFor(c); // `c` may be how the piece was before a cut (the cross-fade's picture)
    if (rect.isEmpty() || !rect.intersects(g.getClipBounds()))
        return;
    const auto shownRect = paintableRect(rect, g.getClipBounds());
    const auto& tracks = doc()->getTracks();
    int index = 0;
    while (index < (int)tracks.size() && tracks[(std::size_t)index].id.value != track.id.value)
        ++index;
    const auto base = lane_.drawnClipColour(track, index, c); // the lane's colour and mute fade
    const auto body = shownRect.toFloat().reduced(1.0f);
    const auto fill = base.brighter(current ? 0.15f : 0.0f).withAlpha(current ? 0.85f : 0.65f);
    g.setColour(fill);
    g.fillRoundedRectangle(body, 4.0f);
    g.setColour(current ? base.brighter(0.6f) : base.darker(0.3f));
    g.drawRoundedRectangle(body, 4.0f, current ? 1.5f : 1.0f);

    const auto look = handles_->asPlayed(c, c, track, rect);
    const auto onLane = theme.colors.bg1.overlaidWith(fill);
    bool drawn = false;
    {
        juce::Graphics::ScopedSaveState state(g);
        handles_->applyWaveformGain(g, c, rect);
        drawn = lane_.paintWaveformFor(g, look, rect, onLane);
    }
    if (!drawn) {
        g.setColour(theme.colors.textPrimary.withAlpha(0.8f));
        g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain));
        g.drawText("No waveform: the audio file is missing or still loading", rect.getIntersection(getLocalBounds()),
                   juce::Justification::centred, true);
    }
    handles_->paintOver(g, c, track, rect);
    if (drawn)
        lane_.clipProcess().paintLoudEdgeOf(g, look, rect, onLane, {body, 4.0f, current ? 1.5f : 1.0f});
}

std::unique_ptr<juce::AccessibilityHandler> AudioClipEditorComponent::createAccessibilityHandler() {
    return makeValueTextHandler(*this, [this] { return getAccessibilityValueText(); });
}

} // namespace synth::ui
