// Concern: fitting a few bent stretches to a drawn lane range -- see CustomLfoWaveFit.h.
#include "UI/Timeline/AutomationLanes/LaneShapes/CustomLfoWaveFit.h"

#include "Modules/Envelope/EnvelopeGenerator.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {

constexpr int kSparseBreaks = 24;         // at most this many breakpoints: every one of them is a point of the wave
constexpr double kSparseTolerance = 0.10; // of the drawn height: how far a stretch may stray before it is split
constexpr double kDenseTolerance = 0.03;  // the same for a freehand drawing, which has no points of its own to keep
constexpr double kProminence = 0.03;      // a freehand peak, valley or jump smaller than this is not a point
constexpr double kStepHeight = 1e-5;      // a jump at least this tall is a step
constexpr double kStraight = 1e-3;        // a stretch this close to its chord is straight
constexpr double kBendGain = 2e-3;        // a bend must improve on the straight line by this much to be used
constexpr int kFitSamples = 64;           // readings of one stretch for its bend
constexpr int kTrialSamples = 24;         // the same while comparing places to split
constexpr int kSplitPlaces = 24;          // evenly spaced places tried for a split, besides the breakpoints
constexpr double kSnapShare = 0.04;       // a breakpoint this close to the best split (share of the stretch) takes it

struct Knot {
    double beat;
    double height;
};

struct Sample {
    double t; // 0..1 along the stretch
    double height;
};

struct Stretch {
    double error = 0.0;
    float bend = 0.0f;
};

// The curve between two knots: readings bunched towards the ends, where a bend is steepest, and the breakpoints in
// between (both sides of a jump).
std::vector<Sample> sampleStretch(const RangeCurve& curve, const Knot& a, const Knot& b, int count) {
    std::vector<Sample> samples;
    const double length = b.beat - a.beat;
    if (!(length > 0.0))
        return samples; // a step: nothing is drawn between two points at one beat
    for (int i = 1; i < count; ++i) {
        const double t = 0.5 - 0.5 * std::cos(3.14159265358979323846 * (double)i / (double)count);
        samples.push_back({t, curve.heightAt(a.beat + length * t)});
    }
    const auto after = [](double beat, const LaneBreak& br) { return beat < br.beat; };
    auto first = std::upper_bound(curve.breaks.begin(), curve.breaks.end(), a.beat, after);
    auto last = first;
    while (last != curve.breaks.end() && last->beat < b.beat)
        ++last;
    const auto stride = 1 + (last - first) / (4 * count); // breakpoints are read too, this many at most
    for (; first < last; first += std::min(stride, last - first)) {
        const double t = (first->beat - a.beat) / length;
        samples.push_back({t, first->before});
        samples.push_back({t, first->after});
    }
    return samples;
}

double errorOf(const std::vector<Sample>& samples, const Knot& a, const Knot& b, float bend) {
    double worst = 0.0;
    for (const auto& s : samples) {
        const double shaped = EnvelopeGenerator::shape((float)s.t, bend);
        worst = std::max(worst, std::abs(a.height + (b.height - a.height) * shaped - s.height));
    }
    return worst;
}

// The bend in [-1, 1] with the smallest worst miss: a coarse scan, then `rounds` scans around the best, each five
// times finer. A straight stretch, or one a bend hardly helps, keeps bend 0.
Stretch fitStretch(const RangeCurve& curve, const Knot& a, const Knot& b, int sampleCount, int rounds) {
    const auto samples = sampleStretch(curve, a, b, sampleCount);
    const Stretch straight{errorOf(samples, a, b, 0.0f), 0.0f};
    if (straight.error <= kStraight || std::abs(b.height - a.height) < kStepHeight)
        return straight;
    Stretch best = straight;
    double centre = 0.0, step = 0.1;
    int reach = 10;
    for (int round = 0; round <= rounds; ++round) {
        for (int i = -reach; i <= reach; ++i) {
            const auto bend = (float)std::clamp(centre + step * i, -1.0, 1.0);
            const double error = errorOf(samples, a, b, bend);
            if (error < best.error)
                best = {error, bend};
        }
        centre = best.bend;
        step /= 5.0;
        reach = 5;
    }
    return best.error > straight.error - kBendGain ? straight : best;
}

Stretch fitFinal(const RangeCurve& curve, const Knot& a, const Knot& b) {
    return fitStretch(curve, a, b, kFitSamples, 3);
}

// Where to split a stretch that strays too far: the place whose worse half strays least, moved onto a nearby
// breakpoint when that is about as good.
double splitBeatFor(const RangeCurve& curve, const Knot& a, const Knot& b, double tolerance) {
    const double length = b.beat - a.beat;
    const auto worseHalf = [&](double beat) {
        const Knot mid{beat, curve.heightAt(beat)};
        return std::max(fitStretch(curve, a, mid, kTrialSamples, 1).error,
                        fitStretch(curve, mid, b, kTrialSamples, 1).error);
    };

    std::vector<double> breakBeats;
    for (const auto& br : curve.breaks)
        if (br.beat > a.beat && br.beat < b.beat)
            breakBeats.push_back(br.beat);
    std::vector<double> places;
    for (int i = 1; i < kSplitPlaces; ++i)
        places.push_back(a.beat + length * (double)i / (double)kSplitPlaces);
    const size_t stride = 1 + breakBeats.size() / kSplitPlaces;
    for (size_t i = 0; i < breakBeats.size(); i += stride)
        places.push_back(breakBeats[i]);

    double best = a.beat + length * 0.5;
    double bestError = worseHalf(best);
    for (const double place : places) {
        const double error = worseHalf(place);
        if (error < bestError) {
            best = place;
            bestError = error;
        }
    }
    for (const double beat : breakBeats)
        if (std::abs(beat - best) <= length * kSnapShare && worseHalf(beat) <= std::max(bestError * 1.15, tolerance))
            return beat;
    return best;
}

// The curve as a list of readings: both ends and every breakpoint, a step as two readings at one beat.
std::vector<Knot> readingsOf(const RangeCurve& curve, double stepHeight) {
    std::vector<Knot> readings{{curve.start, curve.startHeight}};
    for (const auto& br : curve.breaks) {
        if (std::abs(br.after - br.before) > stepHeight)
            readings.push_back({br.beat, br.before});
        readings.push_back({br.beat, br.after});
    }
    readings.push_back({curve.end, curve.endHeight});
    return readings;
}

// One thing a freehand drawing is kept for: a peak or valley (one reading), or a jump (two).
struct Feature {
    size_t first;
    size_t count;
    double weight; // how tall the swing or jump is
};

// The jumps, and the peaks and valleys the curve swings more than kProminence away from on both sides.
std::vector<Feature> featuresOf(const std::vector<Knot>& readings) {
    std::vector<Feature> features;
    for (size_t i = 1; i + 2 < readings.size(); ++i)
        if (readings[i].beat == readings[i + 1].beat)
            features.push_back({i, 2, std::abs(readings[i + 1].height - readings[i].height)});

    size_t high = 0, low = 0, lastKept = 0;
    int direction = 0;
    const auto keep = [&](size_t i) {
        if (i == 0 || i + 1 >= readings.size())
            return;
        features.push_back({i, 1, std::abs(readings[i].height - readings[lastKept].height)});
        lastKept = i;
    };
    for (size_t i = 1; i < readings.size(); ++i) {
        const double h = readings[i].height;
        if (h > readings[high].height)
            high = i;
        if (h < readings[low].height)
            low = i;
        if (direction >= 0 && readings[high].height - h > kProminence) {
            keep(high);
            direction = -1;
            low = i;
        } else if (direction <= 0 && h - readings[low].height > kProminence) {
            keep(low);
            direction = 1;
            high = i;
        }
    }
    return features;
}

// Marks the tallest features that fit in `room` points; equally tall ones are taken evenly along the range, so a dense
// wiggle is thinned everywhere rather than cut off at its end.
void keepTallest(std::vector<Feature> features, size_t room, std::vector<bool>& kept) {
    std::stable_sort(features.begin(), features.end(),
                     [](const Feature& a, const Feature& b) { return a.weight > b.weight + 1e-9; });
    size_t begin = 0;
    while (begin < features.size() && room > 0) {
        size_t end = begin;
        size_t needed = 0;
        while (end < features.size() && features[end].weight > features[begin].weight - 1e-9)
            needed += features[end++].count;
        const size_t tied = end - begin;
        const size_t take = needed <= room ? tied : std::min(tied, room / features[begin].count);
        for (size_t i = 0; i < take; ++i) {
            const auto& f = features[begin + i * tied / take];
            for (size_t k = 0; k < f.count; ++k) {
                if (!kept[f.first + k] && room > 0) {
                    kept[f.first + k] = true;
                    --room;
                }
            }
        }
        if (take < tied)
            break;
        begin = end;
    }
}

// The points of a freehand drawing: the ends, the lowest and highest it reaches, its jumps, peaks and valleys.
std::vector<Knot> freehandKnots(const RangeCurve& curve, size_t budget) {
    const auto readings = readingsOf(curve, kProminence);
    std::vector<bool> kept(readings.size(), false);
    const auto byHeight = [](const Knot& a, const Knot& b) { return a.height < b.height; };
    kept.front() = kept.back() = true;
    kept[(size_t)(std::min_element(readings.begin(), readings.end(), byHeight) - readings.begin())] = true;
    kept[(size_t)(std::max_element(readings.begin(), readings.end(), byHeight) - readings.begin())] = true;
    const auto used = (size_t)std::count(kept.begin(), kept.end(), true);
    keepTallest(featuresOf(readings), budget - std::min(budget, used), kept);

    std::vector<Knot> knots;
    for (size_t i = 0; i < readings.size(); ++i)
        if (kept[i])
            knots.push_back(readings[i]);
    return knots;
}

// Splits the stretch that strays furthest until all are within `tolerance` or the points run out.
void splitUntilClose(const RangeCurve& curve, std::vector<Knot>& knots, std::vector<Stretch>& stretches,
                     double tolerance, size_t budget) {
    const double shortest = (curve.end - curve.start) / 2000.0;
    while (knots.size() < budget) {
        size_t worst = stretches.size();
        double worstError = tolerance;
        for (size_t i = 0; i < stretches.size(); ++i)
            if (stretches[i].error > worstError && knots[i + 1].beat - knots[i].beat > shortest) {
                worstError = stretches[i].error;
                worst = i;
            }
        if (worst == stretches.size())
            return;
        const double beat = splitBeatFor(curve, knots[worst], knots[worst + 1], tolerance);
        knots.insert(knots.begin() + (long)worst + 1, {beat, curve.heightAt(beat)});
        stretches[worst] = fitFinal(curve, knots[worst], knots[worst + 1]);
        stretches.insert(stretches.begin() + (long)worst + 1, fitFinal(curve, knots[worst + 1], knots[worst + 2]));
    }
}

// Drops every point that adds nothing: one whose two neighbours already describe the curve through it.
void dropIdlePoints(const RangeCurve& curve, std::vector<Knot>& knots, std::vector<Stretch>& stretches) {
    for (size_t i = 1; i + 1 < knots.size();) {
        const bool atStep = knots[i].beat == knots[i - 1].beat || knots[i].beat == knots[i + 1].beat;
        const auto merged = atStep ? Stretch{} : fitFinal(curve, knots[i - 1], knots[i + 1]);
        if (atStep || merged.error > kStraight) {
            ++i;
            continue;
        }
        knots.erase(knots.begin() + (long)i);
        stretches[i - 1] = merged;
        stretches.erase(stretches.begin() + (long)i);
    }
}

} // namespace

std::vector<WavePoint> fitWavePoints(const RangeCurve& curve, int maxPoints) {
    const auto budget = (size_t)std::max(2, maxPoints);
    const bool sparse = !curve.freehand && (int)curve.breaks.size() <= kSparseBreaks;
    auto knots = sparse ? readingsOf(curve, kStepHeight) : freehandKnots(curve, budget);
    std::vector<Stretch> stretches;
    for (size_t i = 0; i + 1 < knots.size(); ++i)
        stretches.push_back(fitFinal(curve, knots[i], knots[i + 1]));
    splitUntilClose(curve, knots, stretches, sparse ? kSparseTolerance : kDenseTolerance, budget);
    dropIdlePoints(curve, knots, stretches);

    std::vector<WavePoint> points;
    for (size_t i = 0; i < knots.size(); ++i)
        points.push_back({knots[i].beat, knots[i].height, i < stretches.size() ? stretches[i].bend : 0.0f});
    return points;
}

} // namespace synth::ui
