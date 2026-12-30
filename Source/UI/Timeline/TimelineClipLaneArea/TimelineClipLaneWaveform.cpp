// TimelineClipLaneWaveform.cpp
//
// How a clip's waveform is drawn: from the peaks sidecar (a peak shape in a deep shade of the clip with a denser RMS
// core), and, when a committed clip is zoomed in past one peak bucket per pixel, from the real samples on disk (exact
// columns, or the sample line itself). Also the live-recording strip's columns. TimelineClipLaneArea is declared in
// TimelineClipLaneArea.h; sibling TimelineClipLane*.cpp files in this directory hold the rest of the class.

#include "TimelineClipLaneArea.h"
#include "TimelineClipLaneInternal.h"
#include "WaveformSampleCache.h"
#include "WaveformTime.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TrackColour.h"

#include "Transport/TransportService.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// Below this many samples per pixel the wave is drawn as the sample line itself, not as per-column min/max.
constexpr double kSampleLineSamplesPerPixel = 2.0;
constexpr float kSampleLineWidth = 1.2f;
// Each sample gets a dot once they are this many pixels apart, fading in up to full over the second figure.
constexpr float kDotFadeInFrom = 3.0f;
constexpr float kDotFullAt = 6.0f;
constexpr float kSampleDotRadius = 1.8f;

// The file samples at the edges of `count` pixel columns of a bent clip, from column `first` of `width`.
std::vector<double> bentSampleEdges(const WaveformTime& time, double fileRate, int width, int first, int count) {
    std::vector<double> edges((std::size_t)count + 1);
    for (std::size_t i = 0; i < edges.size(); ++i)
        edges[i] = time.fileSecondsAt((double)(first + (int)i) / (double)width) * fileRate;
    return edges;
}

double widestColumn(const std::vector<double>& edges) {
    double widest = 0.0;
    for (std::size_t i = 1; i < edges.size(); ++i)
        widest = std::max(widest, edges[i] - edges[i - 1]);
    return widest;
}

// The peak columns of a bent clip: each pixel reads the buckets heard during it.
void paintBentPeaks(juce::Graphics& g, juce::Rectangle<int> rect, const synth::PeaksFile::Data& data,
                    const WaveformTime& time, double transportRate, const WaveformInk& ink) {
    const auto bounds = rect.reduced(1);
    const double fileRate = data.sampleRate > 0.0 ? data.sampleRate : transportRate;
    if (bounds.getWidth() <= 0 || bounds.getHeight() <= 0 || data.bucketSize <= 0 || !(fileRate > 0.0))
        return;
    const auto visible = paintableRect(bounds, g.getClipBounds());
    if (visible.getWidth() <= 0)
        return;
    const int first = visible.getX() - bounds.getX();
    const auto edges =
        bentSampleEdges(time, fileRate / (double)data.bucketSize, bounds.getWidth(), first, visible.getWidth());
    const auto columns = synth::PeaksFile::columnsBetween(data.buckets, data.numChannels, edges);
    const auto bodies = data.rms.size() == data.buckets.size()
                            ? synth::PeaksFile::rmsBetween(data.rms, data.numChannels, edges)
                            : std::vector<float>{};
    fillWaveformColumns(g, bounds, first, columns, bodies, ink);
}
} // namespace

using namespace detail;

// The peak envelope is THE waveform, one solid shape in a deep shade of the clip's own colour (the way most DAWs draw
// a clip by default; docs/timeline/clips.md has the comparison); the RMS body is a denser core inside it, a step
// further along the same shade, so it reads as the loudness of one waveform rather than a second grey shape. The shade
// is the clip colour pushed toward black, or toward white on a very dark clip, until it reaches kWaveformMinContrast
// against the clip, so the wave reads on every track colour in every theme. Opaque, so the lane behind never changes
// it.
WaveformInk waveformInkFor(juce::Colour clipOnLane) {
    const juce::Colour clip = clipOnLane.withAlpha(1.0f);
    const juce::Colour target = colourLuminance(clip) > 0.12f ? juce::Colours::black : juce::Colours::white;
    // The lightest shade that reads, so the core still has room to go a step further on a saturated clip.
    juce::Colour peak = clip.interpolatedWith(target, 0.3f);
    for (float t = 0.35f; t <= 1.0f && colourContrast(peak, clip) < kWaveformMinContrast; t += 0.05f)
        peak = clip.interpolatedWith(target, t);
    juce::Colour body = peak.interpolatedWith(target, 0.45f);
    for (float t = 0.55f; t <= 1.0f && colourContrast(body, peak) < kWaveformCoreStep; t += 0.1f)
        body = peak.interpolatedWith(target, t);
    return {peak, body, peak};
}

// The step nearest to the plain warning colour that passes; on a clip near the warning's own hue and lightness none
// may, and the one that stands furthest apart is used.
juce::Colour overLevelInkFor(juce::Colour warning, juce::Colour clipOnLane, juce::Colour wave) {
    const juce::Colour clip = clipOnLane.withAlpha(1.0f);
    juce::Colour best = warning;
    float bestContrast = 0.0f;
    for (int step = 0; step <= 16; ++step)
        for (const auto& target : {juce::Colours::white, juce::Colours::black}) {
            const auto candidate = warning.interpolatedWith(target, (float)step * 0.05f);
            const float contrast = std::min(colourContrast(candidate, clip), colourContrast(candidate, wave));
            if (contrast >= kOverLevelMinContrast)
                return candidate;
            if (contrast > bestContrast) {
                best = candidate;
                bestContrast = contrast;
            }
        }
    return best;
}

namespace {
// A clip too narrow for columns still shows its audio has a waveform: one centred bar across the clip, as tall as the
// loudest peak under it (at least two pixels, so a quiet clip is not lost).
void paintWaveformSummary(juce::Graphics& g, juce::Rectangle<int> rect, const synth::PeaksFile::Data& data,
                          int firstBucket, int bucketCount, const WaveformLevel& level) {
    if (bucketCount <= 0)
        return;
    float peak = 0.0f;
    const std::size_t first = (std::size_t)firstBucket * (std::size_t)data.numChannels;
    const std::size_t last =
        std::min(data.buckets.size(), first + (std::size_t)bucketCount * (std::size_t)data.numChannels);
    for (std::size_t i = first; i < last; ++i)
        peak = std::max({peak, std::abs(data.buckets[i].first), std::abs(data.buckets[i].second)});

    const auto bounds = rect.reduced(0, 1);
    if (bounds.getWidth() <= 0 || bounds.getHeight() <= 0)
        return;
    const int height = juce::jlimit(
        2, bounds.getHeight(), juce::roundToInt(juce::jlimit(0.0f, 1.0f, level(peak)) * (float)bounds.getHeight()));
    g.fillRect(bounds.getX(), bounds.getCentreY() - height / 2, bounds.getWidth(), height);
}

// The parts of `rect` a wave reaches only above full scale: the bands beyond the drawn height of level 1.
juce::RectangleList<int> overLevelBands(juce::Rectangle<int> rect, const WaveformLevel& level) {
    const auto bounds = rect.reduced(1);
    const int reach = (int)std::ceil(level.fullScaleHeight() * (float)bounds.getHeight() * 0.5f);
    juce::RectangleList<int> bands;
    bands.add(bounds.withBottom(bounds.getCentreY() - reach));
    bands.add(bounds.withTop(bounds.getCentreY() + reach));
    return bands;
}
} // namespace

// "Nothing resolves" covers no resolver set, an unresolvable ref, or an unreadable/absent peaks file.
//
// `clip.gainDb` is the gain drawn: above 0 dB it bends the wave through WaveformLevel, and what plays above full scale
// is drawn again in the warning tint. At 0 dB and below the caller's transform scales the picture
// (ClipFadeGainHandles::applyWaveformGain). An `inkOverride` (a folder row's preview) draws the plain shape.
void TimelineClipLaneArea::paintWaveform(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> rect,
                                         juce::Colour onLane, const WaveformInk* inkOverride, double playRate) {
    lastWaveformSource_ = WaveformSource::None;
    const auto* data = findPeaksData(clip.assetRef);
    if (data == nullptr)
        return;

    double bpm = kFallbackBpm;
    double sampleRate = kFallbackSampleRate;
    if (transport_ != nullptr) {
        const auto snap = transport_->getPositionSnapshot();
        if (snap.bpm > 0.0)
            bpm = snap.bpm;
        if (snap.sampleRate > 0.0)
            sampleRate = snap.sampleRate;
        // Under a tempo change the clip spans its own time, not the playhead's tempo.
        const auto& tempo = transport_->getTempoMap();
        if (tempo.hasTempoChanges())
            bpm = tempo.averageBpm(clip.startBeat, clip.startBeat + clip.lengthBeats);
    }
    // A warped clip's beat is its own source tempo's beat, whatever the song tempo is.
    if (clip.sourceBpm > 0.0)
        bpm = clip.sourceBpm;
    // A clip drawn while its stretch is previewed reads its old part of the file into the new span.
    const WaveformTime time{clip, songTempo(), bpm / playRate, playRate};

    WaveformInk ink = inkOverride != nullptr ? *inkOverride : waveformInkFor(onLane);
    if (inkOverride == nullptr)
        ink.level = WaveformLevel::of(clip.gainDb, data->loudest);
    drawWaveformShape(g, clip, rect, *data, time, sampleRate, ink);
    if (inkOverride != nullptr || !ink.level.goesOver())
        return;
    const auto tint = overLevelInkFor(synth::theme::themeOf(*this).colors.warning, onLane, ink.outline);
    juce::Graphics::ScopedSaveState state(g);
    if (g.reduceClipRegion(overLevelBands(rect, ink.level)))
        drawWaveformShape(g, clip, rect, *data, time, sampleRate, {tint, tint, tint, ink.level});
}

// One summary bar, the real samples or the peak columns, by how far the clip is zoomed.
void TimelineClipLaneArea::drawWaveformShape(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> rect,
                                             const synth::PeaksFile::Data& data, const WaveformTime& time,
                                             double sampleRate, const WaveformInk& ink) {
    g.setColour(ink.flat);
    if (rect.getWidth() <= kMinWidthForWaveform) {
        lastWaveformSource_ = WaveformSource::Peaks;
        const auto range = bucketRangeForClip(data, clip.lengthBeats, clip.sourceStartSeconds, time.bpm, sampleRate);
        paintWaveformSummary(g, rect, data, range.firstBucket, range.bucketCount, ink.level);
        return;
    }
    if (paintWaveformFromSamples(g, clip, rect, data, time, sampleRate, ink))
        return;
    lastWaveformSource_ = WaveformSource::Peaks;
    if (time.bends()) {
        paintBentPeaks(g, rect, data, time, sampleRate, ink);
        return;
    }
    const auto range = bucketRangeForClip(data, clip.lengthBeats, clip.sourceStartSeconds, time.bpm, sampleRate);
    paintWaveformColumns(g, rect, data.buckets, data.rms, data.numChannels, range.firstBucket, range.bucketCount, ink);
}

// The audio clip editor's way in: the same painter, peaks cache and sample cache as the lane, so the editor shows the
// waveform the lane shows, only larger (zoomed in far enough it draws the real samples). The lane's own "what did the
// last paint draw from" readout belongs to the lane's paint, so it is kept as it was.
bool TimelineClipLaneArea::paintWaveformFor(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> rect,
                                            juce::Colour onLane) {
    if (clip.assetRef.isEmpty() || !assetExists(clip.assetRef))
        return false;
    const auto lanesOwn = lastWaveformSource_;
    paintWaveform(g, clip, rect, onLane);
    const bool drawn = lastWaveformSource_ != WaveformSource::None;
    lastWaveformSource_ = lanesOwn;
    return drawn;
}

// What paintWaveform draws for `clip` in a rect `width` wide: nothing without peaks, a one-bar summary below
// kMinWidthForWaveform, else the per-column waveform. Read by the test-mode state and the tests.
TimelineClipLaneArea::WaveformShape TimelineClipLaneArea::waveformShapeFor(const synth::Clip& clip, int width) {
    if (findPeaksData(clip.assetRef) == nullptr)
        return WaveformShape::None;
    return width <= kMinWidthForWaveform ? WaveformShape::Summary : WaveformShape::Columns;
}

// Shared by paintWaveform() (a committed clip's peaks) and paintLiveRecordingStrip() (the live accumulator's peaks):
// per x column, the min of mins / max of maxes of the buckets that column covers, so zooming out never skips a loud
// bucket, and with fewer buckets than columns the line between bucket centres (smoothToColumns), so zooming in never
// shows steps.
void TimelineClipLaneArea::paintWaveformColumns(juce::Graphics& g, juce::Rectangle<int> rect,
                                                const std::vector<std::pair<float, float>>& buckets,
                                                const std::vector<float>& rms, int numChannels, int firstBucket,
                                                int bucketCount, const WaveformInk& ink) {
    const auto bounds = rect.reduced(1);
    if (bounds.getWidth() <= 0 || bounds.getHeight() <= 0)
        return;

    // Only the columns being painted: zoomed in, a clip can be millions of pixels wide.
    const auto visible = paintableRect(bounds, g.getClipBounds());
    if (visible.getWidth() <= 0)
        return;
    const int first = visible.getX() - bounds.getX();
    const auto columns = synth::PeaksFile::smoothToColumns(buckets, numChannels, firstBucket, bucketCount,
                                                           bounds.getWidth(), first, visible.getWidth());
    const auto bodies = rms.size() == buckets.size()
                            ? synth::PeaksFile::smoothRmsToColumns(rms, numChannels, firstBucket, bucketCount,
                                                                   bounds.getWidth(), first, visible.getWidth())
                            : std::vector<float>{};
    fillWaveformColumns(g, bounds, first, columns, bodies, ink);
}

// Two filled anti-aliased paths, so the wave is smooth on a 2x display: the peak shape (top edge = max, bottom edge =
// min) in `ink.outline` and, inside it, the RMS core (+-rms clamped to the peak shape) in `ink.body`. Without `bodies`
// one outline path in `ink.flat`. An outline thinner than a pixel is widened to one so silence still shows a hairline.
void fillWaveformColumns(juce::Graphics& g, juce::Rectangle<int> bounds, int firstColumn,
                         const std::vector<std::pair<float, float>>& columns, const std::vector<float>& bodies,
                         const WaveformInk& ink) {
    if (columns.empty())
        return;
    const float midY = (float)bounds.getCentreY();
    const float halfHeight = (float)bounds.getHeight() * 0.5f;
    const auto yFor = [&](float v) { return midY - juce::jlimit(-1.0f, 1.0f, ink.level(v)) * halfHeight; };
    const bool hasBody = bodies.size() == columns.size();

    const float xLeft = (float)(bounds.getX() + firstColumn);
    const float xRight = xLeft + (float)columns.size();
    std::vector<float> outTop(columns.size()), outBottom(columns.size()), bodyTop(columns.size()),
        bodyBottom(columns.size());
    for (std::size_t i = 0; i < columns.size(); ++i) {
        const float lo = std::min(columns[i].first, columns[i].second);
        const float hi = std::max(columns[i].first, columns[i].second);
        float y0 = yFor(hi);
        float y1 = yFor(lo);
        if (y1 - y0 < 1.0f) {
            const float mid = (y0 + y1) * 0.5f;
            y0 = mid - 0.5f;
            y1 = mid + 0.5f;
        }
        outTop[i] = y0;
        outBottom[i] = y1;
        if (hasBody) {
            const float r = juce::jlimit(0.0f, 1.0f, bodies[i]);
            bodyTop[i] = yFor(std::min(hi, r));
            bodyBottom[i] = std::max(yFor(std::max(lo, -r)), bodyTop[i]);
        }
    }

    const auto buildPath = [&](const std::vector<float>& top, const std::vector<float>& bottom) {
        juce::Path path;
        const std::size_t n = top.size();
        path.startNewSubPath(xLeft, top[0]);
        for (std::size_t i = 0; i < n; ++i)
            path.lineTo(xLeft + (float)i + 0.5f, top[i]);
        path.lineTo(xRight, top[n - 1]);
        path.lineTo(xRight, bottom[n - 1]);
        for (std::size_t i = n; i-- > 0;)
            path.lineTo(xLeft + (float)i + 0.5f, bottom[i]);
        path.lineTo(xLeft, bottom[0]);
        path.closeSubPath();
        return path;
    };

    g.setColour(hasBody ? ink.outline : ink.flat);
    g.fillPath(buildPath(outTop, outBottom));
    if (hasBody) {
        g.setColour(ink.body);
        g.fillPath(buildPath(bodyTop, bodyBottom));
    }
}

// Zoomed in past one peak bucket per pixel (fewer than bucketSize samples per pixel) a COMMITTED clip draws its real
// samples: exact per-column min/max with the RMS body, or from under kSampleLineSamplesPerPixel the sample line
// itself. Channels fold the way peaks do: min of mins and max of maxes per column; the line follows, per sample, the
// channel with the largest magnitude. Never used for a live take (its file is still being written; the live strip
// does not come through here) and never when the asset is missing or its read fails; paintWaveform then draws the
// interpolated peaks instead. Only the columns inside the painter's clip rectangle are derived, from a cached block.
bool TimelineClipLaneArea::paintWaveformFromSamples(juce::Graphics& g, const synth::Clip& clip,
                                                    juce::Rectangle<int> rect, const synth::PeaksFile::Data& data,
                                                    const WaveformTime& time, double transportRate,
                                                    const WaveformInk& ink) {
    const auto bounds = rect.reduced(1);
    if (!sampleCache_->hasResolver() || bounds.getWidth() <= 0 || bounds.getHeight() <= 0 ||
        !sampleCache_->canRead(clip.assetRef) || !assetExists(clip.assetRef))
        return false;

    const double fileRate = data.sampleRate > 0.0 ? data.sampleRate : transportRate;
    const auto span = synth::ui::sampleSpanForClip(fileRate, clip.sourceStartSeconds, clip.lengthBeats, time.bpm);
    const bool bent = time.bends();
    double samplesPerPixel = span.numSamples / (double)bounds.getWidth();
    // The even reading is refused here; a bent one once its visible columns are known.
    if (!bent && (samplesPerPixel <= 0.0 || samplesPerPixel >= (double)data.bucketSize))
        return false;

    const auto clipBounds = g.getClipBounds();
    const int xLo = std::max(bounds.getX(), clipBounds.getX());
    const int xHi = std::min(bounds.getRight(), clipBounds.getRight());
    if (xHi <= xLo) {
        lastWaveformSource_ = WaveformSource::SampleColumns; // nothing of it is on screen
        return true;
    }
    const int firstColumn = xLo - bounds.getX();
    const int numColumns = xHi - xLo;
    std::vector<double> edges;
    if (bent) { // the widest column on screen picks the data, so no column skips samples
        edges = bentSampleEdges(time, fileRate, bounds.getWidth(), firstColumn, numColumns);
        samplesPerPixel = widestColumn(edges);
    }
    if (samplesPerPixel <= 0.0 || samplesPerPixel >= (double)data.bucketSize)
        return false;
    const double visibleStart = bent ? edges.front() : span.startSample + (double)firstColumn * samplesPerPixel;
    const double visibleEnd = bent ? edges.back() : visibleStart + (double)numColumns * samplesPerPixel;
    const std::int64_t needStart = std::max<std::int64_t>(0, (std::int64_t)std::floor(visibleStart) - 1);
    const std::int64_t needEnd = (std::int64_t)std::ceil(visibleEnd) + 2;
    if (needEnd - needStart > WaveformSampleCache::kMaxBlockFrames)
        return false;

    std::int64_t blockStart = 0;
    const auto* block = sampleCache_->find(clip.assetRef, needStart, (int)(needEnd - needStart), blockStart);
    if (block == nullptr)
        return false;

    if (samplesPerPixel >= kSampleLineSamplesPerPixel) {
        const auto columns =
            bent ? synth::PeaksFile::sampleColumnsBetween(*block, blockStart, edges)
                 : synth::PeaksFile::sampleColumns(*block, blockStart, visibleStart, samplesPerPixel, numColumns);
        fillWaveformColumns(g, bounds, firstColumn, columns.minMax, columns.rms, ink);
        lastWaveformSource_ = WaveformSource::SampleColumns;
        return true;
    }

    const float midY = (float)bounds.getCentreY();
    const float halfHeight = (float)bounds.getHeight() * 0.5f;
    juce::Path line;
    std::vector<juce::Point<float>> points;
    const int channels = block->getNumChannels();
    const std::int64_t last = std::min<std::int64_t>(needEnd, blockStart + block->getNumSamples() - 1);
    for (std::int64_t i = needStart; i <= last; ++i) {
        float v = 0.0f;
        for (int ch = 0; ch < channels; ++ch) {
            const float sample = block->getReadPointer(ch)[i - blockStart];
            if (std::abs(sample) > std::abs(v))
                v = sample;
        }
        // Summed in double: far into a clip the two terms are millions of pixels and nearly cancel.
        const double along = bent ? time.shareAt((double)i / fileRate) * (double)bounds.getWidth()
                                  : ((double)i - span.startSample) / samplesPerPixel;
        const auto x = (float)((double)bounds.getX() + along);
        const float y = midY - juce::jlimit(-1.0f, 1.0f, ink.level(v)) * halfHeight;
        if (i == needStart)
            line.startNewSubPath(x, y);
        else
            line.lineTo(x, y);
        points.push_back({x, y});
    }
    juce::Graphics::ScopedSaveState guard(g);
    g.reduceClipRegion(bounds);
    g.setColour(ink.outline);
    g.strokePath(line,
                 juce::PathStrokeType(kSampleLineWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float pixelsPerSample = (float)(1.0 / samplesPerPixel);
    const float dotAlpha = juce::jlimit(0.0f, 1.0f, (pixelsPerSample - kDotFadeInFrom) / (kDotFullAt - kDotFadeInFrom));
    if (dotAlpha > 0.0f) {
        g.setColour(ink.outline.withMultipliedAlpha(dotAlpha));
        for (const auto p : points)
            g.fillEllipse(p.x - kSampleDotRadius, p.y - kSampleDotRadius, kSampleDotRadius * 2.0f,
                          kSampleDotRadius * 2.0f);
    }
    lastWaveformSource_ = WaveformSource::SampleLine;
    return true;
}

} // namespace synth::ui
