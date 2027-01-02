// MorphMapNotes.cpp -- see MorphMapNotes.h.
#include "MorphMapNotes.h"
#include "MorphMap.h"
#include "MorphPlot.h"
#include "Music/NoteNames.h"
#include "UI/Layout/ControlMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kFontHeight = 10.0f;
constexpr float kLabelGap = 2.0f;     // from the dot's edge to its name
constexpr float kRowPitch = 12.0f;    // between two notes under each other
constexpr float kColumnGap = 6.0f;    // between two notes side by side
constexpr float kAnchorReach = 12.0f; // a note this near a dot or the ring stands beside it
constexpr float kAnchorClear = 12.0f; // from an anchor's centre to the nearest note's edge: past its selected ring
constexpr float kTogether = 14.0f;    // two notes this near each other share one fan
constexpr double kEaseMs = 45.0;      // the time constant of a note making room
constexpr double kLongestFrameMs = 50.0;
constexpr float kAtRest = 0.05f; // px
constexpr int kSides = 4;        // below, above, right, left

juce::Font labelFont() { return juce::Font(kFontHeight); }

/** Sound with no pitch that sits on the cursor (an Oscillator left running before the first key) is not a note. */
bool isNote(const MorphNoteDot& d) { return d.sounding && (d.note >= 0 || d.shape >= 0); }

float overlap(juce::Rectangle<float> a, juce::Rectangle<float> b) {
    const auto shared = a.getIntersection(b);
    return shared.isEmpty() ? 0.0f : shared.getWidth() * shared.getHeight();
}
} // namespace

juce::Rectangle<float> MorphMapNotes::Drawn::bounds() const {
    const auto c = centre();
    auto area = juce::Rectangle<float>(kDotRadius * 2.0f, kDotRadius * 2.0f).withCentre(c);
    return name.isEmpty() ? area : area.getUnion(labelBounds());
}

juce::Rectangle<float> MorphMapNotes::Drawn::labelBounds() const {
    const auto c = centre();
    return {c.x + kDotRadius + kLabelGap, c.y - kLabelHeight * 0.5f, labelWidth, kLabelHeight};
}

bool MorphMapNotes::isIdle(std::span<const MorphNoteDot> dots) const noexcept {
    return notes_.empty() && std::none_of(dots.begin(), dots.end(), isNote);
}

bool MorphMapNotes::isMoving() const noexcept {
    return std::any_of(notes_.begin(), notes_.end(),
                       [](const Drawn& n) { return n.leaving || n.amount < 1.0f || n.offset != n.target; });
}

/** A voice that plays another note is another dot: the old one leaves where it was. */
void MorphMapNotes::takeVoices(std::span<const MorphNoteDot> dots, const Scene& scene) {
    for (auto& n : notes_)
        n.leaving =
            n.voice >= (int)dots.size() || !isNote(dots[(size_t)n.voice]) || dots[(size_t)n.voice].note != n.note;
    for (int voice = 0; voice < (int)dots.size(); ++voice) {
        const auto& dot = dots[(size_t)voice];
        if (!isNote(dot))
            continue;
        const auto at = morphplot::toPixels(scene.travel, {dot.position[0], dot.position[1]});
        auto it = std::find_if(notes_.begin(), notes_.end(),
                               [&](const Drawn& n) { return n.voice == voice && n.note == dot.note; });
        if (it == notes_.end()) {
            Drawn fresh;
            fresh.voice = voice;
            fresh.note = dot.note;
            if (dot.note >= 0) {
                fresh.name = synth::noteNameWithOctave(dot.note);
                fresh.labelWidth = std::ceil(juce::GlyphArrangement::getStringWidth(labelFont(), fresh.name)) + 1.0f;
            }
            it = notes_.insert(notes_.end(), std::move(fresh));
        }
        it->at = at;
        it->shape = dot.shape;
    }
}

/** The notes of `cluster` in rows of two (three from the fifth on), on the first side of the anchor where they cover
    nothing, or the side where they cover least. A note alone in the open stays exactly where its voice is. */
void MorphMapNotes::placeCluster(const std::vector<Drawn*>& cluster, std::optional<juce::Point<float>> anchor,
                                 const Scene& scene, std::vector<juce::Rectangle<float>>& taken) {
    const int count = (int)cluster.size();
    const int columns = count == 1 ? 1 : count <= 4 ? 2 : 3;
    const int rows = (count + columns - 1) / columns;
    float cell = 0.0f;
    for (const auto* n : cluster)
        cell = juce::jmax(cell, kDotRadius * 2.0f + (n->name.isEmpty() ? 0.0f : kLabelGap + n->labelWidth));
    const juce::Point<float> size{cell * (float)columns + kColumnGap * (float)(columns - 1),
                                  kRowPitch * (float)(rows - 1) + kLabelHeight};
    juce::Point<float> middle;
    for (const auto* n : cluster)
        middle += n->at / (float)count;

    const auto blockOn = [&](int side) {
        juce::Rectangle<float> block(size.x, size.y);
        if (!anchor) {
            block.setPosition(middle.x - (count == 1 ? kDotRadius : size.x * 0.5f), middle.y - size.y * 0.5f);
        } else {
            const auto c = *anchor;
            const float dx = kAnchorClear + size.x * 0.5f, dy = kAnchorClear + size.y * 0.5f;
            const juce::Point<float> to[kSides] = {{0.0f, dy}, {0.0f, -dy - kLabelHeight}, {dx, 0.0f}, {-dx, 0.0f}};
            block = block.withCentre(c + to[side]);
        }
        return block.constrainedWithin(scene.plot.reduced(3.0f));
    };
    const auto covered = [&](juce::Rectangle<float> block) {
        float sum = 0.0f;
        for (const auto& name : scene.names)
            sum += overlap(block, name);
        for (const auto& other : taken)
            sum += overlap(block, other);
        for (const auto& a : scene.anchors)
            sum += overlap(block, juce::Rectangle<float>(18.0f, 18.0f).withCentre(a));
        return sum;
    };

    int side = cluster.front()->side;
    auto block = blockOn(side);
    if (anchor)
        for (float best = covered(block); int candidate : {0, 1, 2, 3}) {
            if (best <= 0.0f)
                break;
            const auto other = blockOn(candidate);
            if (const float cover = covered(other); cover < best - 0.5f) {
                best = cover;
                block = other;
                side = candidate;
            }
        }
    taken.push_back(block);
    for (int i = 0; i < count; ++i) {
        auto& n = *cluster[(size_t)i];
        n.side = side;
        const juce::Point<float> spot{block.getX() + (cell + kColumnGap) * (float)(i % columns) + kDotRadius,
                                      block.getY() + kRowPitch * (float)(i / columns) + kLabelHeight * 0.5f};
        n.target = spot - n.at;
    }
}

void MorphMapNotes::layOut(const Scene& scene) {
    std::vector<Drawn*> waiting;
    for (auto& n : notes_)
        if (!n.leaving)
            waiting.push_back(&n);
    // Low notes first, so a chord always fans out the same way round.
    std::sort(waiting.begin(), waiting.end(), [](const Drawn* a, const Drawn* b) {
        return a->note != b->note ? a->note < b->note : a->voice < b->voice;
    });
    std::vector<juce::Rectangle<float>> taken;
    const auto take = [&](juce::Point<float> round, float reach, std::optional<juce::Point<float>> anchor) {
        std::vector<Drawn*> cluster;
        for (auto* n : waiting)
            if (n->at.getDistanceFrom(round) <= reach)
                cluster.push_back(n);
        if (cluster.empty())
            return;
        std::erase_if(waiting, [&](Drawn* n) { return std::find(cluster.begin(), cluster.end(), n) != cluster.end(); });
        placeCluster(cluster, anchor, scene, taken);
    };
    for (const auto& anchor : scene.anchors)
        take(anchor, kAnchorReach, anchor);
    while (!waiting.empty())
        take(waiting.front()->at, kTogether, std::nullopt);
}

juce::Rectangle<float> MorphMapNotes::sync(std::span<const MorphNoteDot> dots, const Scene& scene, double nowMs,
                                           bool animate) {
    if (isIdle(dots))
        return {};
    const auto before = notes_;
    const double frame = isMoving() ? juce::jlimit(0.0, kLongestFrameMs, nowMs - lastMs_) : 0.0;
    lastMs_ = nowMs;
    reduced_ = prefersReducedMotion();
    takeVoices(dots, scene);
    layOut(scene);

    const float grow = (float)(frame / motionMs(control_motion::kGrowMs, control_motion::kReducedMs));
    const float shrink = (float)(frame / motionMs(control_motion::kShrinkMs, control_motion::kReducedMs));
    const float ease = reduced_ ? 1.0f : 1.0f - (float)std::exp(-frame / kEaseMs);
    for (auto& n : notes_) {
        const bool isNew = std::none_of(before.begin(), before.end(),
                                        [&](const Drawn& b) { return b.voice == n.voice && b.note == n.note; });
        if (!animate)
            n.amount = n.leaving ? 0.0f : 1.0f;
        else if (!isNew)
            n.amount = juce::jlimit(0.0f, 1.0f, n.leaving ? n.amount - shrink : n.amount + grow);
        if (n.leaving)
            continue;
        n.offset = !animate || isNew ? n.target : n.offset + (n.target - n.offset) * ease;
        if (n.offset.getDistanceFrom(n.target) < kAtRest)
            n.offset = n.target;
    }
    std::erase_if(notes_, [](const Drawn& n) { return n.leaving && n.amount <= 0.0f; });

    juce::Rectangle<float> dirty;
    const auto add = [&](const Drawn& n) {
        const auto area = n.bounds().expanded(3.0f);
        dirty = dirty.isEmpty() ? area : dirty.getUnion(area);
    };
    const auto same = [](const Drawn& a, const Drawn& b) {
        return a.voice == b.voice && a.note == b.note && a.shape == b.shape && a.leaving == b.leaving &&
               juce::exactlyEqual(a.amount, b.amount) && a.centre().getDistanceFrom(b.centre()) < kAtRest;
    };
    const auto missingFrom = [&](const Drawn& n, const std::vector<Drawn>& list) {
        return std::none_of(list.begin(), list.end(), [&](const Drawn& other) { return same(n, other); });
    };
    for (const auto& n : before)
        if (missingFrom(n, notes_))
            add(n);
    for (const auto& n : notes_)
        if (missingFrom(n, before))
            add(n);
    return dirty;
}

void MorphMapNotes::paint(juce::Graphics& g, const synth::theme::Colors& colors,
                          const std::function<juce::Colour(int)>& colourOf) const {
    g.setFont(labelFont());
    for (const auto& n : notes_) {
        const float scale = reduced_    ? 1.0f
                            : n.leaving ? control_motion::shrinkScale(1.0f - n.amount)
                                        : control_motion::growScale(n.amount);
        const float alpha = reduced_ ? n.amount : 1.0f;
        const float r = kDotRadius * scale;
        const auto dot = juce::Rectangle<float>(r * 2.0f, r * 2.0f).withCentre(n.centre());
        g.setColour(colourOf(n.shape).withMultipliedAlpha(alpha));
        g.fillEllipse(dot);
        g.setColour(colors.textPrimary.withMultipliedAlpha(alpha));
        g.drawEllipse(dot, 1.0f);
        if (n.name.isNotEmpty()) {
            g.setColour(colors.textPrimary.withMultipliedAlpha(n.amount));
            g.drawText(n.name, n.labelBounds().expanded(0.0f, 1.0f), juce::Justification::centredLeft, false);
        }
    }
}

// ---- the map's side ----

juce::Rectangle<float> MorphMap::nameArea(const juce::String& name, juce::Point<float> c) const {
    if (!showLabels_ || name.isEmpty())
        return {};
    const bool leftSide = c.x > (float)getWidth() * 0.65f;
    const auto area = juce::Rectangle<float>(72.0f, 14.0f).withCentre({c.x, c.y - 14.0f});
    return area.withX(leftSide ? c.x - 76.0f : c.x + 4.0f);
}

/** What the notes keep clear of as the map is drawn now. */
static MorphMapNotes::Scene
noteScene(const MorphMap& map, bool cursorVisible,
          const std::function<juce::Rectangle<float>(const juce::String&, juce::Point<float>)>& nameArea) {
    MorphMapNotes::Scene scene{map.getPlotArea(), map.getTravelArea(), {}, {}};
    const auto& dots = map.getDots();
    const auto font = labelFont();
    for (int i = 0; i < (int)dots.size(); ++i) {
        const auto place = map.getDrawnDot(i);
        const auto c = map.toPixels(place.x, place.y);
        scene.anchors.push_back(c);
        const auto& name = dots[(size_t)i].name;
        if (const auto area = nameArea(name, c); !area.isEmpty()) {
            const float width = juce::jmin(area.getWidth(), juce::GlyphArrangement::getStringWidth(font, name) + 2.0f);
            scene.names.push_back(c.x > (float)map.getWidth() * 0.65f ? area.withLeft(area.getRight() - width)
                                                                      : area.withWidth(width));
        }
    }
    if (cursorVisible) {
        const auto ring = map.getDrawnCursor();
        scene.anchors.push_back(map.toPixels(ring.x, ring.y));
    }
    return scene;
}

bool MorphMap::syncNotes(std::span<const synth::MorphNoteDot> notes, double nowMs) {
    if (notes_->isIdle(notes))
        return false;
    const bool animate = !animationsOff() && (isShowing() || animatesOffScreenForTest());
    const auto scene = noteScene(*this, cursorVisible_, [this](const auto& name, auto c) { return nameArea(name, c); });
    const auto dirty = notes_->sync(notes, scene, nowMs, animate);
    if (!dirty.isEmpty())
        repaint(dirty.getSmallestIntegerContainer());
    return !dirty.isEmpty() || notes_->isMoving();
}

void MorphMap::paintNotes(juce::Graphics& g) const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    notes_->paint(g, colors, [&](int shape) {
        return shape >= 0 && shape < (int)dots_.size() ? getDrawnDotColour(shape) : colors.bg0;
    });
}

} // namespace synth::ui
