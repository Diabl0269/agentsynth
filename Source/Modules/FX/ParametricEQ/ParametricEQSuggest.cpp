// ParametricEQSuggest.cpp -- from what was heard to a few EQ bands. docs/modules/fx-modules.md#suggesting-bands.
//
// The balance of a sound is a line through the octave or so either side of each band; what stands off that line is what
// a band could even out. A song is not noise, though: a held note is a narrow peak, the space between two notes a hole,
// and neither is a fault of the sound. So a stretch only counts when it stands out both along the tops of the spectrum
// (gaps filled) and along its floor (single notes removed), clear of both its sides, and by no more than an EQ band
// could have done. The bands are then chosen by what they do to that same measure of balance.
#include "ParametricEQSuggest.h"

#include "Modules/FX/ParametricEQ/ParametricEQFilterDesign.h"
#include "Modules/FX/ParametricEQ/ParametricEQSuggestedBand.h"
#include <algorithm>
#include <cmath>

namespace synth::eq {

namespace {
constexpr int kBands = kNumListenBands;
constexpr float kSilenceDb = -90.0f;
constexpr float kUnderPeakDb = 45.0f;     // quieter than this under the loudest band is not part of the sound
constexpr float kUnderNearbyDb = 24.0f;   // nor is this far under a band within an octave: only what leaks from it
constexpr float kFullUnderPeakDb = 30.0f; // from here up a band counts in full, and only here is a boost allowed
constexpr float kBodyDb = 20.0f;          // the part of a sound this close to its loudest band is its body
constexpr int kMinBandsInBody = 13;       // a body of two octaves or less is one hump: a sub, a sine
constexpr int kNoteReach = 1;             // bands either side: a peak or gap up to twice this wide is a note's
constexpr float kRoundedOver = 1.5f;      // bands: how far the balance is smoothed before it is judged
constexpr int kLineReach = 8;             // bands either side the balance line is fitted through
constexpr double kFarOffDb = 3.0;         // a band this far off the line has half a say in it
constexpr int kSideFrom = 4, kSideTo = 7; // where a stretch's sides are, in bands from it
constexpr float kClearOfSidesDb = 3.0f;
constexpr float kSoundItselfDb = 16.0f, kTrustRampDb = 7.0f;
constexpr float kDeepestCutDb = -6.0f, kHighestBoostDb = 2.5f;
constexpr float kSmallestGainDb = 1.0f;
constexpr float kClashCutDb = 3.0f, kClashFrom = 0.3f;
constexpr float kCutCost = 0.08f, kBoostCost = 0.25f; // what a dB of change costs against a dB of imbalance
constexpr int kMinBandsApart = 3;
constexpr float kLowShelfUpToHz = 100.0f, kHighShelfFromHz = 8000.0f;
constexpr std::array<float, 4> kPeakQs = {0.5f, 0.7071f, 1.0f, 1.3f}; // narrower would follow single notes

using Curve = std::array<float, kBands>;

float squared(float x) { return x * x; }
int clampBand(int band) { return std::clamp(band, 0, kBands - 1); }
/** The smaller of two where they agree on the side, otherwise 0. */
float agreed(float a, float b) { return a * b <= 0.0f ? 0.0f : std::abs(a) < std::abs(b) ? a : b; }

struct Sound {
    std::array<bool, kBands> heard{};
    Curve weight{}; // under one where several bands share one analysis bin
    Curve tops{}, floor{};
};

/** The highest (`sign` 1) or lowest (-1) value within `reach` heard bands. */
Curve extreme(const Curve& in, const std::array<bool, kBands>& heard, int reach, float sign) {
    Curve out = in;
    for (int b = 0; b < kBands; ++b)
        for (int o = clampBand(b - reach); heard[(size_t)b] && o <= clampBand(b + reach); ++o)
            if (heard[(size_t)o] && sign * in[(size_t)o] > sign * out[(size_t)b])
                out[(size_t)b] = in[(size_t)o];
    return out;
}

/** Rounds a curve off, over the bands that are heard, so an answer follows the sound and not the notes just played. */
Curve smoothed(const Curve& in, const std::array<bool, kBands>& heard) {
    Curve out = in;
    for (int b = 0; b < kBands; ++b) {
        if (!heard[(size_t)b])
            continue;
        float total = 0.0f, share = 0.0f;
        for (int o = clampBand(b - kLineReach); o <= clampBand(b + kLineReach); ++o)
            if (heard[(size_t)o]) {
                const float k = std::exp(-0.5f * squared((float)(o - b) / kRoundedOver));
                total += k * in[(size_t)o];
                share += k;
            }
        out[(size_t)b] = total / share;
    }
    return out;
}

Sound listenTo(const EqMeasurement& measured, float peakDb) {
    Sound s;
    for (int b = 0; b < kBands; ++b) {
        float nearby = kSilentBandDb;
        for (int o = clampBand(b - kListenBandsPerOctave); o <= clampBand(b + kListenBandsPerOctave); ++o)
            nearby = std::max(nearby, measured.balanceDb[(size_t)o]);
        s.heard[(size_t)b] =
            measured.balanceDb[(size_t)b] >= std::max({kSilenceDb, peakDb - kUnderPeakDb, nearby - kUnderNearbyDb});
        const double wide = ListenBand::highHz(b) - ListenBand::lowHz(b);
        s.weight[(size_t)b] = measured.binHz > 0.0 ? (float)std::min(1.0, wide / measured.binHz) : 1.0f;
    }
    const auto withoutNotes = [&](float first) {
        return smoothed(extreme(extreme(measured.balanceDb, s.heard, kNoteReach, first), s.heard, kNoteReach, -first),
                        s.heard);
    };
    s.tops = withoutNotes(1.0f);
    s.floor = withoutNotes(-1.0f);
    return s;
}

/** Takes the balance line out of a curve: a straight line through the bands either side of each one, so a sound that
 *  simply falls away with frequency, or that ends, is not out of balance. What lies far off the line in `shape` has
 *  less say in it, or a loud stretch would lift the line and leave its neighbours looking too quiet. */
class OffTheLine {
public:
    OffTheLine(const Curve& shape, const Sound& sound) {
        for (int b = 0; b < kBands; ++b)
            if (sound.heard[(size_t)b])
                fit(b, shape, sound);
    }

    Curve of(const Curve& in) const {
        Curve out{};
        for (int b = 0; b < kBands; ++b) {
            const auto& row = rows_[(size_t)b];
            for (int i = 0; i < kRow; ++i)
                out[(size_t)b] += row[(size_t)i] * in[(size_t)clampBand(b - kLineReach + i)];
        }
        return out;
    }

private:
    static constexpr int kRow = 2 * kLineReach + 1;

    void fit(int band, const Curve& shape, const Sound& sound) {
        auto& row = rows_[(size_t)band];
        double level = 0.0, slope = 0.0;
        for (int round = 0; round < 4; ++round) {
            std::array<double, kRow> k{};
            double s = 0, sx = 0, sxx = 0;
            for (int i = 0; i < kRow; ++i) {
                const int o = band - kLineReach + i, x = i - kLineReach;
                if (o < 0 || o >= kBands || !sound.heard[(size_t)o])
                    continue;
                const double off = round == 0 ? 0.0 : (shape[(size_t)o] - level - slope * x) / kFarOffDb;
                k[(size_t)i] = (1.0 - std::abs(x) / (kLineReach + 1.0)) * sound.weight[(size_t)o] / (1.0 + off * off);
                s += k[(size_t)i];
                sx += k[(size_t)i] * x;
                sxx += k[(size_t)i] * x * x;
            }
            const double det = s * sxx - sx * sx;
            level = slope = 0.0;
            for (int i = 0; i < kRow; ++i) {
                const int x = i - kLineReach;
                const double y = shape[(size_t)clampBand(band + x)];
                const double share = k[(size_t)i] * (det > 1.0e-6 ? (sxx - sx * x) / det : 1.0 / s);
                level += share * y;
                slope += det > 1.0e-6 ? k[(size_t)i] * (s * x - sx) / det * y : 0.0;
                row[(size_t)i] = (float)((x == 0 ? 1.0 : 0.0) - share);
            }
        }
    }

    std::array<std::array<float, kRow>, kBands> rows_{};
};

/** How far a band stands above (or, negative, below) both of its sides: 0 on a slope, a plateau or the corner where a
 *  sound starts to fall away. A side with no sound counts as far below. */
float prominence(const Curve& in, const Sound& sound, int band) {
    const auto over = [&](int direction) {
        float total = 0.0f;
        int count = 0;
        for (int step = kSideFrom; step <= kSideTo; ++step)
            if (const int o = band + direction * step; o >= 0 && o < kBands && sound.heard[(size_t)o]) {
                total += in[(size_t)o];
                ++count;
            }
        return count > 0 ? in[(size_t)band] - total / (float)count : kSoundItselfDb;
    };
    return agreed(over(-1), over(1));
}

/** What the bands have to do, and how far they may go where. */
struct Task {
    Sound sound;
    Curve over{};               // how far each band stands out
    Curve deepest{}, highest{}; // the limits for a band centred here
};

/** How much of a band's reach may be used at its centre: 1 where the sound stands clear of both sides by what an EQ
 *  band could have done, less where it hardly does, and 0 for a hump so tall that it is the sound itself: a kick's
 *  thump, a growl's vowel. */
float trustAt(const Sound& sound, int band) {
    const float a = prominence(sound.tops, sound, band), b = prominence(sound.floor, sound, band);
    return std::min(1.0f, std::abs(agreed(a, b)) / kClearOfSidesDb) *
           std::clamp((kSoundItselfDb - std::max(std::abs(a), std::abs(b))) / kTrustRampDb, 0.0f, 1.0f);
}

Task taskFor(const EqMeasurement& measured, float peakDb, const Sound& sound, const OffTheLine& offTheLine) {
    Task t{sound, {}, {}, {}};
    const Curve tops = offTheLine.of(sound.tops), floor = offTheLine.of(sound.floor);
    for (int band = 0; band < kBands; ++band) {
        const auto b = (size_t)band;
        if (!sound.heard[b])
            continue;
        t.over[b] = agreed(tops[b], floor[b]);
        // The limits count what the EQ already does there, so Suggest after Apply does not go on for ever.
        const float under = peakDb - measured.balanceDb[b], now = measured.curveDb[b];
        const float loud = std::clamp((kUnderPeakDb - under) / (kUnderPeakDb - kFullUnderPeakDb), 0.0f, 1.0f);
        const float trust = trustAt(sound, band) * loud;
        if (t.over[b] > 0.0f)
            t.deepest[b] = std::clamp(kDeepestCutDb * trust - now, kDeepestCutDb, 0.0f);
        else if (loud == 1.0f)
            t.highest[b] = std::clamp(kHighestBoostDb * trust - now, 0.0f, kHighestBoostDb);
        if (measured.clash[b] >= kClashFrom && measured.otherDb[b] >= measured.editedStripDb[b]) {
            const float cut = kClashCutDb * std::min(1.0f, (measured.clash[b] - kClashFrom) / (1.0f - kClashFrom));
            t.over[b] = std::max(0.0f, t.over[b]) + cut;
            t.deepest[b] = std::clamp(t.deepest[b] - cut, kDeepestCutDb, 0.0f);
            t.highest[b] = 0.0f;
        }
    }
    return t;
}

Curve responseOf(const EqSuggestedBand& band) {
    Curve out{};
    for (int b = 0; b < kBands; ++b)
        out[(size_t)b] = bandMagnitudeDb(band.type, band.freqHz, band.gainDb, band.q, ListenBand::centreHz(b));
    return out;
}

Curve sum(const Curve& a, const Curve& b) {
    Curve out = a;
    for (size_t i = 0; i < out.size(); ++i)
        out[i] += b[i];
    return out;
}

class Fit {
public:
    Fit(const Task& task, const OffTheLine& offTheLine)
        : task_(task)
        , offTheLine_(offTheLine) {}

    std::vector<EqSuggestedBand> run(int most) {
        while ((int)bands_.size() < most) {
            const auto next = bestBand();
            if (std::abs(next.band.gainDb) < kSmallestGainDb)
                break;
            bands_.push_back(next.band);
            refine();
        }
        std::erase_if(bands_, [](const EqSuggestedBand& band) { return std::abs(band.gainDb) < kSmallestGainDb; });
        std::sort(bands_.begin(), bands_.end(),
                  [](const EqSuggestedBand& a, const EqSuggestedBand& b) { return a.freqHz < b.freqHz; });
        return bands_;
    }

private:
    struct Tried {
        EqSuggestedBand band;
        float miss = 0.0f;
    };

    /** What is still out of balance under `response`, plus a little for every change; a boost of silence costs most. */
    float missOf(const Curve& response) const {
        const Curve moved = offTheLine_.of(response);
        float total = 0.0f;
        for (size_t b = 0; b < response.size(); ++b) {
            if (!task_.sound.heard[b]) {
                total += 4.0f * squared(std::max(0.0f, response[b]));
                continue;
            }
            const float cost = response[b] > 0.0f ? kBoostCost : kCutCost;
            total += task_.sound.weight[b] * (squared(task_.over[b] + moved[b]) + cost * squared(response[b]));
        }
        return total;
    }

    Curve totalWithout(size_t skipped) const {
        Curve total{};
        for (size_t i = 0; i < bands_.size(); ++i)
            if (i != skipped)
                total = sum(total, responseOf(bands_[i]));
        return total;
    }

    /** `band` with the gain, within the limits at its centre, that misses least on top of `rest`. */
    Tried bestGain(EqSuggestedBand band, const Curve& rest) const {
        const double exact = std::log2(band.freqHz / ListenBand::centreHz(0)) * kListenBandsPerOctave;
        const auto at = (size_t)clampBand((int)std::lround(exact));
        float low = task_.deepest[at], high = task_.highest[at];
        const auto missAt = [&](float gain) {
            band.gainDb = gain;
            return missOf(sum(rest, responseOf(band)));
        };
        while (high - low > 0.1f) { // the miss has one valley over the gain
            const float a = low + (high - low) / 3.0f, b = high - (high - low) / 3.0f;
            if (missAt(a) < missAt(b))
                high = b;
            else
                low = a;
        }
        band.gainDb = 0.5f * (low + high);
        return {band, missAt(band.gainDb)};
    }

    bool tooNearAnother(float hz) const {
        return std::any_of(bands_.begin(), bands_.end(), [hz](const EqSuggestedBand& band) {
            return std::abs(std::log2(hz / band.freqHz)) * (float)kListenBandsPerOctave < (float)kMinBandsApart;
        });
    }

    /** The one more band that brings the sound closest to its balance. */
    Tried bestBand() const {
        const Curve rest = totalWithout(bands_.size());
        Tried best{{}, missOf(rest)};
        const auto consider = [&](BandType type, float hz, float q) {
            if (const auto tried = bestGain({type, hz, 0.0f, q}, rest); tried.miss < best.miss)
                best = tried;
        };
        for (int b = 0; b < kBands; ++b) {
            const float hz = ListenBand::centreHz(b);
            if ((task_.deepest[(size_t)b] == 0.0f && task_.highest[(size_t)b] == 0.0f) || tooNearAnother(hz))
                continue;
            for (const float q : kPeakQs)
                consider(BandType::Peak, hz, q);
            if (hz <= kLowShelfUpToHz)
                consider(BandType::LowShelf, hz, kPeakQs[1]);
            if (hz >= kHighShelfFromHz)
                consider(BandType::HighShelf, hz, kPeakQs[1]);
        }
        return best;
    }

    /** Moves every band a little, with the others in place, for as long as that helps. */
    void refine() {
        for (const float step : {1.06f, 1.03f, 1.015f})
            for (int round = 0; round < 4; ++round)
                for (size_t i = 0; i < bands_.size(); ++i)
                    bands_[i] = nudged(bands_[i], totalWithout(i), step);
    }

    EqSuggestedBand nudged(const EqSuggestedBand& band, const Curve& rest, float step) const {
        Tried best = bestGain(band, rest);
        const auto consider = [&](const EqSuggestedBand& moved) {
            const bool shelfOut = (moved.type == BandType::LowShelf && moved.freqHz > kLowShelfUpToHz) ||
                                  (moved.type == BandType::HighShelf && moved.freqHz < kHighShelfFromHz);
            if (shelfOut)
                return;
            if (const auto tried = bestGain(moved, rest); tried.miss < best.miss)
                best = tried;
        };
        for (const float by : {1.0f / step, step}) {
            auto moved = best.band;
            moved.freqHz *= by;
            consider(moved);
        }
        for (const float by : {1.0f / (step * step), step * step}) {
            auto moved = best.band;
            moved.q = std::clamp(moved.q * by, kPeakQs.front(), kPeakQs.back());
            if (moved.type == BandType::Peak)
                consider(moved);
        }
        return best.band;
    }

    const Task& task_;
    const OffTheLine& offTheLine_;
    std::vector<EqSuggestedBand> bands_;
};
} // namespace

EqMeasurement::EqMeasurement() {
    balanceDb.fill(kSilentBandDb);
    editedStripDb.fill(kSilentBandDb);
    otherDb.fill(kSilentBandDb);
}

std::vector<EqSuggestedBand> suggestBands(const EqMeasurement& heard, int freeSlots) {
    const float peakDb = *std::max_element(heard.balanceDb.begin(), heard.balanceDb.end());
    const auto inBody = [peakDb](float db) { return db >= std::max(kSilenceDb, peakDb - kBodyDb); };
    if (std::count_if(heard.balanceDb.begin(), heard.balanceDb.end(), inBody) < kMinBandsInBody)
        return {};
    const Sound sound = listenTo(heard, peakDb);
    Curve middle{};
    for (size_t b = 0; b < middle.size(); ++b)
        middle[b] = 0.5f * (sound.tops[b] + sound.floor[b]);
    const OffTheLine offTheLine(middle, sound);
    const Task task = taskFor(heard, peakDb, sound, offTheLine);
    return Fit(task, offTheLine).run(std::min(kMaxSuggestedBands, freeSlots));
}

float suggestedResponseDb(const std::vector<EqSuggestedBand>& bands, float freqHz, float amount) {
    float total = 0.0f;
    for (const auto& band : bands)
        total += bandMagnitudeDb(band.type, band.freqHz, band.gainDb * amount, band.q, freqHz);
    return total;
}

} // namespace synth::eq
