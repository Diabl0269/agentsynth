// DrumIdeas: starter patterns, variations and randomized patterns (see DrumIdeas.h). Patterns are written as text, one
// character per sixteenth: X an accent, x a hit, o a ghost, . nothing.

#include "DrumIdeas.h"
#include "DrumIdeasInternal.h"
#include "Modules/Envelope/NoteLength.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <set>

namespace synth::ui::drumideas {

namespace {

constexpr int kKick = 36, kRim = 37, kSnare = 38, kClap = 39, kClosedHat = 42, kTom = 45, kOpenHat = 46, kCymbal = 49,
              kCowbell = 56;
constexpr int kAccentVelocity = 120, kHitVelocity = 96, kGhostVelocity = 50;
constexpr int kSixteenths = 16;
constexpr double kEpsilon = 1.0e-6;
constexpr double kWildAmount = 0.95;

struct Row {
    int pitch;
    const char* pattern; ///< 16 characters
};

// A roll: extra hits between the sixteenths, at `step` sixteenths into the bar (fractions allowed).
struct Roll {
    double step;
    int pitch;
    int velocity;
};

struct StyleData {
    std::vector<Row> rows;
    std::vector<Roll> rolls;
    int stepsPerBar = 16;
};

const StyleData& dataFor(Style style) {
    static const std::map<Style, StyleData> table = {
        {Style::House,
         {{{kKick, "X...X...X...X..."},
           {kClap, "....X.......X..."},
           {kOpenHat, "..X...X...X...X."},
           {kClosedHat, "o.o...o.o.o...o."}},
          {}}},
        {Style::Techno,
         {{{kKick, "X...X...X...X..."},
           {kClap, "....x.......x..."},
           {kClosedHat, "oxoxoxoxoxoxoxox"},
           {kOpenHat, "..x.......x....."},
           {kRim, "......x.......x."}},
          {}}},
        {Style::HipHop,
         {{{kKick, "X.....x..x.x...."},
           {kSnare, "....X.......X..."},
           {kClosedHat, "x.x.x.x.x.x.x.x."},
           {kOpenHat, "..............x."}},
          {}}},
        {Style::Trap,
         {{{kKick, "X..x......x....."},
           {kSnare, "........X......."},
           {kClap, "........x......."},
           {kClosedHat, "x.x.x.x.x.x.x.o."},
           {kOpenHat, "......x........."}},
          {{14.0, kClosedHat, 80},
           {14.5, kClosedHat, 70},
           {15.0, kClosedHat, 90},
           {15.5, kClosedHat, 100},
           {6.5, kClosedHat, 70},
           {7.5, kClosedHat, 80},
           {11.5, kClosedHat, 70}},
          32}},
        {Style::DrumAndBass,
         {{{kKick, "X.........x....."},
           {kSnare, "....X..o.o..X..."},
           {kClosedHat, "x.x.x.x.x.x.x.x."},
           {kCymbal, "X..............."}},
          {}}},
        {Style::Breakbeat,
         {{{kKick, "X.x.......x....."},
           {kSnare, "....X..o.o..X..o"},
           {kClosedHat, "x.x.x.x.x.x.x.x."},
           {kCymbal, "X.......x......."}},
          {}}},
        {Style::Rock,
         {{{kKick, "X.....x.X......."},
           {kSnare, "....X.......X..."},
           {kClosedHat, "x.x.x.x.x.x.x.x."},
           {kCymbal, "X..............."}},
          {}}},
        {Style::Funk,
         {{{kKick, "X..x..x...x.x..."},
           {kSnare, "....X..o.o..X..o"},
           {kClosedHat, "xoxoxoxoxoxoxoxo"},
           {kOpenHat, "......x........."}},
          {}}},
        {Style::Disco,
         {{{kKick, "X...X...X...X..."},
           {kSnare, "....X.......X..."},
           {kClap, "....x.......x..."},
           {kClosedHat, "x.x.x.x.x.x.x.x."},
           {kOpenHat, "..X...X...X...X."}},
          {}}},
        {Style::Reggaeton,
         {{{kKick, "X...X...X...X..."},
           {kSnare, "...X..X....X..X."},
           {kClosedHat, "x.x.x.x.x.x.x.x."},
           {kRim, "....o.......o..."}},
          {}}},
        {Style::Afrobeat,
         {{{kKick, "X.......x.x....."},
           {kSnare, "....X.......X..."},
           {kClosedHat, "x.x.x.x.x.x.x.x."},
           {kCowbell, "X..X..X...X.X..."},
           {kTom, "......x.......x."}},
          {}}},
        {Style::LoFi,
         {{{kKick, "X.....o...x....."},
           {kSnare, "....x.......x..."},
           {kClosedHat, "o.x.o.x.o.x.o.x."},
           {kRim, "..............o."}},
          {}}},
    };
    return table.at(style);
}

int velocityOf(char c) {
    switch (c) {
    case 'X':
        return kAccentVelocity;
    case 'x':
        return kHitVelocity;
    case 'o':
        return kGhostVelocity;
    default:
        return 0;
    }
}

synth::MidiNote makeHit(double startBeat, double lengthBeats, int pitch, int velocity) {
    synth::MidiNote note;
    note.startBeat = startBeat;
    note.lengthBeats = lengthBeats;
    note.pitch = pitch;
    note.velocity = std::clamp(velocity, 1, 127);
    return note;
}

void sortNotes(std::vector<synth::MidiNote>& notes) {
    std::stable_sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) {
        return a.startBeat != b.startBeat ? a.startBeat < b.startBeat : a.pitch < b.pitch;
    });
}

double barStartAt(double beat, const Grid& grid) {
    return grid.cells.restartsAtBars() ? grid.cells.bars()[(size_t)grid.cells.barOf(beat)].start : 0.0;
}

// The position inside its bar of a note, as a fraction in [0, 1) of the song's first bar length: in a shorter bar the
// pattern stops early, in a longer one it starts over.
double barFraction(double startBeat, const Grid& grid) {
    const double bar = std::max(kEpsilon, grid.beatsPerBar);
    const double position = std::fmod(startBeat - barStartAt(startBeat, grid), bar) / bar;
    return position < 0.0 ? position + 1.0 : position;
}

bool nearFraction(double fraction, double target) {
    return std::abs(fraction - target) < 1.0e-4 || std::abs(fraction - target - 1.0) < 1.0e-4;
}

bool isHat(int pitch) noexcept { return pitch == 42 || pitch == 44 || pitch == 46; }

// A kick on a bar's first beat, or a snare on a backbeat (the second and fourth quarter of the bar): the hits a groove
// stands on.
bool isProtected(const synth::MidiNote& note, const Grid& grid) {
    const double fraction = barFraction(note.startBeat, grid);
    if (isKick(note.pitch))
        return nearFraction(fraction, 0.0);
    return isSnare(note.pitch) && (nearFraction(fraction, 0.25) || nearFraction(fraction, 0.75));
}

// Whether any note of `pitchTest` starts within half a step of `startBeat`.
template <typename Pred>
bool occupied(const std::vector<synth::MidiNote>& notes, double startBeat, double stepBeats, Pred pitchTest) {
    return std::any_of(notes.begin(), notes.end(), [&](const auto& n) {
        return pitchTest(n.pitch) && std::abs(n.startBeat - startBeat) < stepBeats * 0.5;
    });
}

} // namespace

synth::DrumCellGrid Grid::cellGrid() const {
    return cells.step() > 0.0 ? cells : synth::DrumCellGrid(lengthBeats, stepBeats);
}

std::vector<synth::DrumCellGrid::Bar> Grid::bars() const {
    if (cells.restartsAtBars())
        return cells.bars();
    const double bar = std::max(kEpsilon, beatsPerBar);
    const int count = std::max(1, static_cast<int>(std::ceil(lengthBeats / bar - kEpsilon)));
    std::vector<synth::DrumCellGrid::Bar> result;
    for (int b = 0; b < count; ++b)
        result.push_back({b * bar, bar});
    return result;
}

bool isKick(int pitch) noexcept { return pitch == 35 || pitch == 36; }
bool isSnare(int pitch) noexcept { return pitch == 38 || pitch == 40; }

juce::String styleName(Style style) {
    static const char* const names[] = {"House", "Techno", "Hip hop", "Trap",      "Drum and bass", "Breakbeat",
                                        "Rock",  "Funk",   "Disco",   "Reggaeton", "Afrobeat",      "Lo-fi"};
    return names[static_cast<int>(style)];
}

Style styleAt(int index) { return static_cast<Style>(std::clamp(index, 0, kStyleCount - 1)); }

int requiredStepsPerBar(Style style) noexcept { return dataFor(style).stepsPerBar; }

std::vector<synth::MidiNote> starter(Style style, const Grid& grid) {
    const auto& data = dataFor(style);
    const double sixteenth = grid.beatsPerBar / kSixteenths;
    std::vector<synth::MidiNote> notes;
    const auto addPattern = [&](double from, double barEnd) {
        const auto add = [&](double step, int pitch, int velocity, double length) {
            const double start = from + step * sixteenth;
            if (start > -kEpsilon && start < std::min(barEnd, grid.lengthBeats) - kEpsilon)
                notes.push_back(makeHit(start, std::min(length, barEnd - start), pitch, velocity));
        };
        for (const auto& row : data.rows)
            for (int step = 0; step < kSixteenths; ++step)
                if (const int velocity = velocityOf(row.pattern[step]); velocity > 0)
                    add(step, row.pitch, velocity, sixteenth);
        for (const auto& roll : data.rolls)
            add(roll.step, roll.pitch, roll.velocity, sixteenth * 0.5);
    };
    for (const auto& bar : grid.bars())
        for (double from = 0.0; from < bar.length - kEpsilon; from += grid.beatsPerBar)
            addPattern(bar.start + from, bar.start + bar.length);
    sortNotes(notes);
    return notes;
}

std::vector<ChangedCell> changedCells(const std::vector<synth::MidiNote>& before,
                                      const std::vector<synth::MidiNote>& after, const synth::DrumCellGrid& grid) {
    using Key = std::pair<int, int>;
    const auto index = [&grid](const std::vector<synth::MidiNote>& notes) {
        std::map<Key, std::multiset<int>> cells;
        for (const auto& note : notes)
            cells[{note.pitch, grid.cellOf(note.startBeat)}].insert(note.velocity);
        return cells;
    };
    const auto a = index(before);
    const auto b = index(after);
    std::set<Key> keys;
    for (const auto& [key, velocities] : a)
        keys.insert(key);
    for (const auto& [key, velocities] : b)
        keys.insert(key);
    std::vector<ChangedCell> changed;
    for (const auto& key : keys) {
        const auto ia = a.find(key);
        const auto ib = b.find(key);
        if (ia == a.end() || ib == b.end() || ia->second != ib->second)
            changed.push_back(key);
    }
    return changed;
}

//==============================================================================
// Fills
namespace {
constexpr double kSixteenthBeats = 0.25;
constexpr int kRollFirstVelocity = 60, kRollLastVelocity = 120, kTomVelocity = 100;
constexpr int kTomPitches[] = {50, 48, 47, 45}; // high to low, two sixteenths each

// The hits a fill writes into a bar that starts at `barStart`, ending at `barEnd`.
std::vector<synth::MidiNote> fillHits(Fill fill, double barStart, double barEnd) {
    std::vector<synth::MidiNote> hits;
    const int beats = fill == Fill::SnareRoll ? 1 : 2;
    const double spanStart = std::max(barStart, barEnd - beats);
    const int count = static_cast<int>(std::lround((barEnd - spanStart) / kSixteenthBeats));
    for (int i = 0; i < count; ++i) {
        const double start = spanStart + i * kSixteenthBeats;
        if (fill == Fill::SnareRoll) {
            const int velocity =
                kRollFirstVelocity + (count > 1 ? (kRollLastVelocity - kRollFirstVelocity) * i / (count - 1) : 0);
            auto note = makeHit(start, kSixteenthBeats, kSnare, velocity);
            note.repeat = i >= count - 2 ? 2 : 1;
            // A roll divides its own sixteenth, whatever grid is on screen when it is added.
            if (note.repeat > 1)
                note.repeatStep = {0, {synth::NoteKind::straight, kFillDenominator}};
            hits.push_back(note);
        } else {
            hits.push_back(makeHit(start, kSixteenthBeats, kTomPitches[std::min(3, i / 2)], kTomVelocity));
        }
    }
    return hits;
}
} // namespace

juce::String fillName(Fill fill) { return fill == Fill::SnareRoll ? "Snare roll" : "Tom fill"; }

std::vector<int> fillBars(const Grid& grid, bool everyFourthBar) {
    const int bars = static_cast<int>(grid.bars().size());
    std::vector<int> result;
    if (!everyFourthBar || bars < 4)
        return {bars - 1};
    for (int b = 3; b < bars; b += 4)
        result.push_back(b);
    return result;
}

std::vector<synth::MidiNote> addFill(const std::vector<synth::MidiNote>& notes, const Grid& grid, Fill fill,
                                     bool everyFourthBar) {
    const int beats = fill == Fill::SnareRoll ? 1 : 2;
    std::vector<synth::MidiNote> result = notes;
    std::vector<synth::MidiNote> added;
    const auto bars = grid.bars();
    for (const int index : fillBars(grid, everyFourthBar)) {
        const auto& bar = bars[(size_t)index];
        const double barStart = bar.start;
        const double barEnd = barStart + bar.length;
        const double spanStart = std::max(barStart, barEnd - beats);
        result.erase(std::remove_if(result.begin(), result.end(),
                                    [&](const auto& n) {
                                        return !isKick(n.pitch) && n.startBeat >= spanStart - kEpsilon &&
                                               n.startBeat < barEnd - kEpsilon;
                                    }),
                     result.end());
        for (const auto& hit : fillHits(fill, barStart, barEnd))
            if (hit.startBeat > -kEpsilon && hit.startBeat < grid.lengthBeats - kEpsilon)
                added.push_back(hit);
    }
    result.insert(result.end(), added.begin(), added.end());
    sortNotes(result);
    return result;
}

//==============================================================================
namespace {

struct VaryState {
    std::vector<synth::MidiNote>& notes;
    const Grid& grid;
    juce::Random& rng;
    bool wild;
    const synth::DrumCellGrid cells = grid.cellGrid();

    int bars() const { return static_cast<int>(grid.bars().size()); }

    // Whether that drum already has a hit nearer to `startBeat` than half a cell.
    bool taken(double startBeat, int pitch) const {
        return occupied(notes, startBeat, cells.shortestLength(), [pitch](int p) { return p == pitch; });
    }

    // A random step of the clip that is not a bar's first beat or a backbeat, as a start in beats; negative when none.
    double randomOffStep() {
        for (int attempt = 0; attempt < 12; ++attempt) {
            const double start = cells.start(rng.nextInt(cells.count()));
            const double fraction = barFraction(start, grid);
            if (!nearFraction(fraction, 0.0) && !nearFraction(fraction, 0.25) && !nearFraction(fraction, 0.75) &&
                start < grid.lengthBeats - kEpsilon)
                return start;
        }
        return -1.0;
    }

    void addGhost(int pitch, int lo, int hi) {
        const double start = randomOffStep();
        if (start >= 0.0 && !taken(start, pitch))
            notes.push_back(makeHit(start, cells.length(cells.cellOf(start)), pitch, lo + rng.nextInt(hi - lo + 1)));
    }

    std::vector<size_t> indicesWhere(const std::function<bool(const synth::MidiNote&)>& test) const {
        std::vector<size_t> out;
        for (size_t i = 0; i < notes.size(); ++i)
            if (test(notes[i]))
                out.push_back(i);
        return out;
    }

    size_t pick(const std::vector<size_t>& indices) { return indices[(size_t)rng.nextInt((int)indices.size())]; }

    bool mayChange(const synth::MidiNote& note) const { return wild || !isProtected(note, grid); }

    void removeHat() {
        const auto hats = indicesWhere([this](const auto& n) { return isHat(n.pitch) && mayChange(n); });
        if (!hats.empty())
            notes.erase(notes.begin() + static_cast<std::ptrdiff_t>(pick(hats)));
    }

    void moveHat() {
        const auto hats = indicesWhere([this](const auto& n) { return isHat(n.pitch) && mayChange(n); });
        if (hats.empty())
            return;
        auto& note = notes[pick(hats)];
        const auto target = cells.moved(note.startBeat, rng.nextBool() ? 1 : -1);
        if (target && *target < grid.lengthBeats - kEpsilon && !taken(*target, note.pitch))
            note.startBeat = *target;
    }

    void swapForOpenHat() {
        const auto closed = indicesWhere([this](const auto& n) {
            const double fraction = barFraction(n.startBeat, grid) * kSixteenths;
            return n.pitch == kClosedHat && std::abs(std::fmod(fraction, 4.0) - 2.0) < 1.0e-3 && mayChange(n);
        });
        if (closed.empty())
            return;
        auto& note = notes[pick(closed)];
        note.pitch = kOpenHat;
        note.velocity = std::max(note.velocity, kHitVelocity);
    }

    // Wild only: take a backbeat or a first-beat kick out, or shift a backbeat snare a step.
    void breakTheGroove() {
        const auto stands = indicesWhere([this](const auto& n) { return isProtected(n, grid); });
        if (stands.empty())
            return;
        const size_t i = pick(stands);
        const auto later = cells.moved(notes[i].startBeat, 1);
        if (rng.nextBool() || !later || *later >= grid.lengthBeats - kEpsilon)
            notes.erase(notes.begin() + static_cast<std::ptrdiff_t>(i));
        else
            notes[i].startBeat = *later;
    }

    void humanise(double amount) {
        const int count = static_cast<int>(std::lround(amount * 0.5 * static_cast<double>(notes.size())));
        const int spread = 2 + static_cast<int>(std::lround(amount * 12.0));
        for (int k = 0; k < count && !notes.empty(); ++k) {
            auto& note = notes[(size_t)rng.nextInt((int)notes.size())];
            const int floorVelocity = isProtected(note, grid) ? 60 : 1;
            note.velocity = std::clamp(note.velocity + rng.nextInt(2 * spread + 1) - spread, floorVelocity, 127);
        }
    }

    void applyOne() {
        const int ops = wild ? 8 : 7;
        switch (rng.nextInt(ops)) {
        case 0:
            addGhost(kSnare, 28, 50);
            break;
        case 1:
            addGhost(kClosedHat, 45, 80);
            break;
        case 2:
            removeHat();
            break;
        case 3:
            moveHat();
            break;
        case 4:
            addGhost(kKick, 70, 100);
            break;
        case 5:
            swapForOpenHat();
            break;
        case 6:
            addGhost(kSnare, 28, 50);
            break;
        default:
            breakTheGroove();
            break;
        }
    }
};

} // namespace

namespace {

// A drum and a start, rounded well below a step, so two hits can be matched by key.
std::pair<int, long long> hitKey(const synth::MidiNote& note) {
    return {note.pitch, std::llround(note.startBeat * 1.0e5)};
}

std::set<std::pair<int, long long>> hitKeys(const std::vector<synth::MidiNote>& notes) {
    std::set<std::pair<int, long long>> keys;
    for (const auto& note : notes)
        keys.insert(hitKey(note));
    return keys;
}

// Pulls a take toward `style`: per bar, up to 1 + round(amount * 5) of the style's hits are added and up to half that
// many hits the style does not have, in the drums the style plays, are dropped. A hit of the `source` pattern is never
// added, so a take cannot get back what it just took out. Only hits on a step of the clip's own grid are added (a
// coarser grid skips the finer hits), and what vary protects stays as it is unless Wild.
void leanToward(std::vector<synth::MidiNote>& notes, const std::vector<synth::MidiNote>& source, const Grid& grid,
                Style style, double amount, int bars, juce::Random& rng, bool wild) {
    const auto target = starter(style, grid);
    std::set<int> lanes;
    for (const auto& hit : target)
        lanes.insert(hit.pitch);
    const auto targetKeys = hitKeys(target);
    const auto sourceKeys = hitKeys(source);
    const auto noteKeys = hitKeys(notes);
    const auto cells = grid.cellGrid();
    std::vector<synth::MidiNote> missing;
    for (const auto& hit : target)
        if (cells.isCellStart(hit.startBeat) && (wild || !isProtected(hit, grid)) && noteKeys.count(hitKey(hit)) == 0 &&
            sourceKeys.count(hitKey(hit)) == 0)
            missing.push_back(hit);
    const int adds = (1 + static_cast<int>(std::lround(amount * 5.0))) * bars;
    for (int i = 0; i < adds && !missing.empty(); ++i) {
        const auto at = static_cast<std::ptrdiff_t>(rng.nextInt(static_cast<int>(missing.size())));
        notes.push_back(missing[(size_t)at]);
        missing.erase(missing.begin() + at);
    }
    std::vector<size_t> extra;
    for (size_t n = 0; n < notes.size(); ++n)
        if (lanes.count(notes[n].pitch) > 0 && (wild || !isProtected(notes[n], grid)) &&
            targetKeys.count(hitKey(notes[n])) == 0)
            extra.push_back(n);
    std::vector<bool> dropped(notes.size(), false);
    for (int i = 0; i < adds / 2 && !extra.empty(); ++i) {
        const auto at = static_cast<size_t>(rng.nextInt(static_cast<int>(extra.size())));
        dropped[extra[at]] = true;
        extra[at] = extra.back();
        extra.pop_back();
    }
    size_t index = 0;
    notes.erase(std::remove_if(notes.begin(), notes.end(), [&](const auto&) { return dropped[index++]; }), notes.end());
}

} // namespace

std::vector<synth::MidiNote> detail::varyNotes(const std::vector<synth::MidiNote>& notes, const Grid& grid,
                                               double amount, int seed, std::optional<Style> style) {
    amount = std::clamp(amount, 0.0, 1.0);
    juce::Random rng(seed);
    auto result = notes;
    VaryState state{result, grid, rng, amount >= kWildAmount};
    const int bars = state.bars();
    const int changes = (1 + static_cast<int>(std::lround(amount * 10.0))) * bars;
    for (int i = 0; i < changes; ++i)
        state.applyOne();
    state.humanise(amount);
    if (style)
        leanToward(result, notes, grid, *style, amount, bars, rng, state.wild);
    sortNotes(result);
    return result;
}

Variation vary(const std::vector<synth::MidiNote>& notes, const Grid& grid, double amount, int seed,
               std::optional<Style> style) {
    Variation result;
    result.notes = detail::varyNotes(notes, grid, amount, seed, style);
    result.changed = changedCells(notes, result.notes, grid.cellGrid());
    return result;
}

//==============================================================================
namespace {

using detail::RowOdds;

// Chances at density 0 and 1 for each drum; the odds between them are interpolated.
double lerp(double a, double b, double t) { return a + (b - a) * t; }

RowOdds oddsFor(int pitch, double d) {
    switch (pitch) {
    case kClap:
        return {pitch, lerp(0.0, 0.05, d), lerp(0.15, 0.35, d), lerp(0.0, 0.08, d), lerp(0.0, 0.05, d), kHitVelocity};
    case kClosedHat:
        return {pitch, lerp(0.3, 0.9, d), lerp(0.3, 0.9, d), lerp(0.25, 0.95, d), lerp(0.0, 0.7, d), 85};
    case kOpenHat:
        return {pitch, lerp(0.0, 0.05, d), lerp(0.0, 0.1, d), lerp(0.05, 0.3, d), lerp(0.0, 0.1, d), 90};
    case kTom:
        return {pitch, 0.0, lerp(0.0, 0.08, d), lerp(0.0, 0.12, d), lerp(0.0, 0.1, d), 90};
    case kCymbal:
        return {pitch, lerp(0.05, 0.5, d), 0.0, 0.0, 0.0, 100};
    default: // cowbell
        return {pitch, 0.0, lerp(0.0, 0.1, d), lerp(0.0, 0.1, d), lerp(0.0, 0.06, d), 90};
    }
}

RowOdds kickOdds(double d) { return {kKick, 1.0, lerp(0.5, 0.8, d), lerp(0.05, 0.3, d), lerp(0.0, 0.2, d), 105}; }
RowOdds snareOdds(double d) { return {kSnare, 0.0, 0.0, lerp(0.0, 0.1, d), lerp(0.0, 0.3, d), 40}; }

bool kept(int pitch) { return isKick(pitch) || isSnare(pitch); }

} // namespace

std::vector<RowOdds> detail::randomRows(double density, bool keepKickAndSnare) {
    std::vector<RowOdds> rows;
    if (!keepKickAndSnare) {
        rows.push_back(kickOdds(density));
        rows.push_back(snareOdds(density));
    }
    for (const int pitch : {kClap, kClosedHat, kOpenHat, kTom, kCymbal, kCowbell})
        rows.push_back(oddsFor(pitch, density));
    return rows;
}

double detail::stepChance(const RowOdds& row, const Grid& grid, double startBeat, double density) {
    const double fraction = barFraction(startBeat, grid) * kSixteenths; // sixteenths into the bar
    const bool downbeat = nearFraction(fraction / kSixteenths, 0.0);
    const bool backbeat = std::abs(fraction - 4.0) < 1.0e-3 || std::abs(fraction - 12.0) < 1.0e-3;
    const bool beat = std::abs(std::fmod(fraction, 4.0)) < 1.0e-3;
    const bool eighth = std::abs(std::fmod(fraction, 4.0) - 2.0) < 1.0e-3;
    if (row.pitch == kSnare && backbeat)
        return 0.92;
    if (row.pitch == kClap && backbeat)
        return lerp(0.25, 0.5, density);
    return downbeat ? row.downbeat : beat ? row.beat : eighth ? row.eighth : row.sixteenth;
}

Variation randomize(const std::vector<synth::MidiNote>& notes, const Grid& grid, double density, bool keepKickAndSnare,
                    int seed) {
    density = std::clamp(density, 0.0, 1.0);
    juce::Random rng(seed);
    Variation result;
    if (keepKickAndSnare)
        for (const auto& note : notes)
            if (kept(note.pitch))
                result.notes.push_back(note);

    const auto rows = detail::randomRows(density, keepKickAndSnare);

    const auto cells = grid.cellGrid();
    for (int step = 0; step < cells.count(); ++step) {
        const double start = cells.start(step);
        if (start >= grid.lengthBeats - kEpsilon)
            break;
        const double fraction = barFraction(start, grid) * kSixteenths;
        const bool backbeat = std::abs(fraction - 4.0) < 1.0e-3 || std::abs(fraction - 12.0) < 1.0e-3;
        for (const auto& row : rows) {
            const double chance = detail::stepChance(row, grid, start, density);
            if (rng.nextDouble() >= chance)
                continue;
            const bool ghost = row.pitch == kSnare && !backbeat;
            const int velocity = ghost ? row.velocity + rng.nextInt(16) : row.velocity + rng.nextInt(19) - 6;
            result.notes.push_back(makeHit(start, cells.length(step), row.pitch, velocity));
        }
    }
    sortNotes(result.notes);
    result.changed = changedCells(notes, result.notes, cells);
    return result;
}

} // namespace synth::ui::drumideas
