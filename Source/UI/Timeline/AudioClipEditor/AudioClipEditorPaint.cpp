// AudioClipEditorComponent: painting (header, the clip with its waveform, fades and handles, the playhead), the
// screen-reader text.

#include "AudioClipEditorComponent.h"

#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/FocusRing.h"
#include "UI/ModuleViews/ModuleViewAccessibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kPlayheadLineWidth = 1.5f;
constexpr int kReadoutWidth = 320;

// The clip as its track holds it: the handles find the clip's crossfade by its place in `track.clips`.
const synth::Clip* clipInTrack(const synth::Track& track, synth::ClipId id) {
    const auto it = std::find_if(track.clips.begin(), track.clips.end(), [id](const auto& c) { return c.id == id; });
    return it != track.clips.end() ? &*it : nullptr;
}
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
    return c != nullptr ? c->name + ", " + headerReadout() : juce::String();
}

void AudioClipEditorComponent::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.fillAll(theme.colors.bg1);
    const auto* c = clip();
    paintHeader(g, c);
    auto* d = doc();
    const auto* track = c != nullptr && d != nullptr ? d->getTrackForClip(clipId_) : nullptr;
    const auto* stored = track != nullptr ? clipInTrack(*track, clipId_) : nullptr;
    if (stored != nullptr)
        paintBody(g, *stored, *track);
    if (hasPlayhead_ && isOpen()) {
        const auto strip = playheadStrip();
        g.setColour(theme.colors.accent);
        g.fillRect(juce::Rectangle<float>((float)strip.getCentreX() - kPlayheadLineWidth * 0.5f, (float)strip.getY(),
                                          kPlayheadLineWidth, (float)strip.getHeight()));
    }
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
    auto readout = header.removeFromRight(std::min(kReadoutWidth, header.getWidth() / 2)).reduced(6, 0);
    paintClipEditorName(g, theme, header.withTrimmedLeft(3), c->name);
    g.setColour(theme.colors.textMuted);
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value, juce::Font::plain));
    g.drawText(headerReadout(), readout, juce::Justification::centredRight, true);
}

// The clip body as the lane draws a selected clip, at the editor's size: its track colour, the waveform as tall as the
// gain makes it, then the fades and handles over it from the same code as the lane.
void AudioClipEditorComponent::paintBody(juce::Graphics& g, const synth::Clip& c, const synth::Track& track) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto rect = clipBodyBounds();
    if (rect.isEmpty())
        return;
    const auto& tracks = doc()->getTracks();
    const int index = (int)(&track - tracks.data());
    const auto base = synth::ui::resolveTrackColour(track.colourArgb, index, track.muted || c.muted);
    const auto body = rect.toFloat().reduced(1.0f);
    const auto fill = base.brighter(0.15f).withAlpha(0.85f);
    g.setColour(fill);
    g.fillRoundedRectangle(body, 4.0f);
    g.setColour(base.brighter(0.6f));
    g.drawRoundedRectangle(body, 4.0f, 1.5f);

    bool drawn = false;
    {
        juce::Graphics::ScopedSaveState state(g);
        handles_->applyWaveformGain(g, c, rect);
        drawn = lane_.paintWaveformFor(g, c, rect, theme.colors.bg1.overlaidWith(fill));
    }
    if (!drawn) {
        g.setColour(theme.colors.textPrimary.withAlpha(0.8f));
        g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain));
        g.drawText("No waveform: the audio file is missing or still loading", rect, juce::Justification::centred, true);
    }
    handles_->paintOver(g, c, track, rect, true);
    paintFocusRing(g, body.expanded(2.0f), *this, 5.0f);
}

std::unique_ptr<juce::AccessibilityHandler> AudioClipEditorComponent::createAccessibilityHandler() {
    return makeValueTextHandler(*this, [this] { return getAccessibilityValueText(); });
}

} // namespace synth::ui
