#include "ModCurveGlyphMorph.h"

#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/ReducedMotion.h"
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace synth::ui {

GlyphLevels glyphLevels(const synth::ModCurve& curve) {
    synth::ModCurve::Table table;
    curve.renderTable(table);
    GlyphLevels levels{};
    for (int i = 0; i <= kGlyphSteps; ++i) {
        const float t = (float)i / (float)kGlyphSteps;
        levels[(size_t)i] =
            juce::jlimit(0.0f, 1.0f, table[(size_t)juce::roundToInt(t * (float)synth::ModCurve::kTableSize)]);
    }
    return levels;
}

void paintGlyphLevels(juce::Graphics& g, juce::Rectangle<float> area, const GlyphLevels& levels, juce::Colour colour,
                      float thickness) {
    juce::Path path;
    for (int i = 0; i <= kGlyphSteps; ++i) {
        const float t = (float)i / (float)kGlyphSteps;
        const juce::Point<float> p(area.getX() + t * area.getWidth(),
                                   area.getBottom() - levels[(size_t)i] * area.getHeight());
        if (i == 0)
            path.startNewSubPath(p);
        else
            path.lineTo(p);
    }
    g.setColour(colour);
    g.strokePath(path, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

namespace glyph_morph {

namespace {

// A morph whose first frame has not been painted this long after its change lands: an owner that is not on screen
// would otherwise play a stale morph the moment it is shown again.
constexpr double kStartGraceMs = 1000.0;
// Past this many keys the settled ones are dropped (a dropped key lands on its next change, as a new one does).
constexpr size_t kMaxEntries = 256;

struct Entry {
    synth::ModCurve target;
    GlyphLevels from{};
    GlyphLevels to{};
    double changedAt = 0.0;
    std::optional<double> startedAt; // the first painted frame
    double durationMs = 0.0;
    bool lastDrawnMid = false;
    bool adopt = false; // the next change lands: the key's owner shows a newly opened document
};

struct Store {
    std::map<GlyphKey, Entry> entries;
    std::set<GlyphKey> live;
    std::function<double()> clock;
};

Store& store() {
    static Store s;
    return s;
}

double now() { return store().clock ? store().clock() : juce::Time::getMillisecondCounterHiRes(); }

float progressOf(const Entry& e, double at) {
    if (e.durationMs <= 0.0)
        return 1.0f;
    if (!e.startedAt.has_value())
        return at - e.changedAt > kStartGraceMs * (double)motionFilmScale() ? 1.0f : 0.0f;
    return (float)juce::jlimit(0.0, 1.0, (at - *e.startedAt) / e.durationMs);
}

GlyphLevels levelsAt(const Entry& e, float progress) {
    if (progress >= 1.0f)
        return e.to;
    const float eased = easeOutCubic(progress);
    GlyphLevels out{};
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = e.from[i] + (e.to[i] - e.from[i]) * eased;
    return out;
}

void land(Entry& e) {
    e.from = e.to;
    e.durationMs = 0.0;
    e.startedAt.reset();
}

void trim() {
    auto& entries = store().entries;
    if (entries.size() <= kMaxEntries)
        return;
    const double at = now();
    for (auto it = entries.begin(); it != entries.end();)
        it = progressOf(it->second, at) >= 1.0f && !it->second.lastDrawnMid ? entries.erase(it) : std::next(it);
}

} // namespace

// A change while a morph runs starts the next one from the levels drawn now, so a quick second edit bends the glyph
// on from where it is instead of jumping back to the first edit's start.
void observe(GlyphKey key, const synth::ModCurve& curve) {
    auto& entries = store().entries;
    const auto found = entries.find(key);
    if (found == entries.end()) {
        trim();
        Entry e;
        e.target = curve;
        e.to = glyphLevels(curve);
        land(e);
        entries.emplace(key, e);
        return;
    }
    auto& e = found->second;
    const bool adopt = std::exchange(e.adopt, false);
    if (e.target == curve)
        return;
    if (adopt) {
        e.target = curve;
        e.to = glyphLevels(curve);
        land(e);
        return;
    }
    const double at = now();
    e.from = levelsAt(e, progressOf(e, at));
    e.to = glyphLevels(curve);
    e.target = curve;
    e.changedAt = at;
    e.startedAt.reset();
    e.durationMs = KeyedPointTween::kMs * (double)motionFilmScale();
    if (store().live.count(key) > 0 || animationsOff() || prefersReducedMotion())
        land(e);
}

GlyphLevels drawn(GlyphKey key) {
    auto& entries = store().entries;
    const auto found = entries.find(key);
    if (found == entries.end())
        return glyphLevels(synth::ModCurve::linear());
    auto& e = found->second;
    const double at = now();
    float progress = progressOf(e, at);
    if (!e.startedAt.has_value() && progress < 1.0f) {
        e.startedAt = at;
        progress = 0.0f;
    }
    e.lastDrawnMid = progress < 1.0f;
    return levelsAt(e, progress);
}

bool isMorphing(GlyphKey key) {
    const auto& entries = store().entries;
    const auto found = entries.find(key);
    return found != entries.end() && progressOf(found->second, now()) < 1.0f;
}

bool needsFrame(GlyphKey key) {
    const auto& entries = store().entries;
    const auto found = entries.find(key);
    return found != entries.end() && (found->second.lastDrawnMid || progressOf(found->second, now()) < 1.0f);
}

bool anyNeedsFrame() {
    for (const auto& [key, e] : store().entries)
        if (needsFrame(key))
            return true;
    return false;
}

void setLiveDrag(GlyphKey key, bool live) {
    if (!live) {
        store().live.erase(key);
        return;
    }
    store().live.insert(key);
    if (const auto found = store().entries.find(key); found != store().entries.end())
        land(found->second); // a morph in flight gives way to the drag
}

bool isLiveDrag(GlyphKey key) { return store().live.count(key) > 0; }

void setClockForTest(std::function<double()> clock) { store().clock = std::move(clock); }

// Node ids restart in a newly opened document, so a key can name a card of the old one; its owner's first change after
// the load is that document's curve, never an edit to morph. The first observe of an unchanged curve clears the mark
// too, so the next real edit morphs as usual.
void forgetDocument() {
    for (auto& [key, e] : store().entries) {
        land(e);
        e.adopt = true;
    }
    store().live.clear();
}

void resetForTest() {
    store().entries.clear();
    store().live.clear();
}

} // namespace glyph_morph

namespace {
class GlyphStateProbe final
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    GlyphStateProbe(const juce::String& id, std::function<void(juce::DynamicObject&)> fill)
        : fill_(std::move(fill)) {
        setComponentID(id);
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(false);
        setAccessible(false);
        setBounds(0, 0, 1, 1);
    }
    void addTestModeState(juce::DynamicObject& into) const override {
        if (fill_)
            fill_(into);
    }

private:
    std::function<void(juce::DynamicObject&)> fill_;
};
} // namespace

std::unique_ptr<juce::Component> makeGlyphStateProbe(const juce::String& id,
                                                     std::function<void(juce::DynamicObject&)> fill) {
    return std::make_unique<GlyphStateProbe>(id, std::move(fill));
}

GlyphMorphPump::GlyphMorphPump(juce::Component& owner)
    : owner_(owner)
    , vblank_(&owner) {}

void GlyphMorphPump::follow(GlyphKey key, std::function<void()> onFrame) {
    if (key != key_)
        driver_.stop();
    key_ = key;
    onFrame_ = std::move(onFrame);
    if (!glyph_morph::needsFrame(key) || driver_.isRunning())
        return;
    start();
}

// The run lasts one glide; its last frame repaints once more and starts another run while the morph still goes (a
// stalled first frame or a slowed film makes the morph outlast a run). Animations Off never morphs, so it never loops.
void GlyphMorphPump::start() {
    const auto frame = [this] {
        if (onFrame_)
            onFrame_();
        else
            owner_.repaint();
    };
    driver_.start(
        vblank_, KeyedPointTween::kMs, [](float t) { return t; }, [frame](float) { frame(); },
        [this, frame] {
            frame();
            if (glyph_morph::isMorphing(key_) && !animationsOff())
                start();
        });
}

} // namespace synth::ui
