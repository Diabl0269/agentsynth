// TrackDropPreview.cpp: the light on the folder a drag would drop into, and the held rows' way to their new indent
// (TrackDropPreview.h).
#include "TrackDropPreview.h"

#include "UI/Layout/FadeVisibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr double kDropPreviewMs = 120.0;
constexpr float kDropRingRadius = 3.0f;
} // namespace

TrackDropPreview::TrackDropPreview() {
    setInterceptsMouseClicks(false, false);
    setWantsKeyboardFocus(false);
    setAccessible(false);
    setVisible(false);
}

void TrackDropPreview::begin(TrackDrag drag, std::vector<FolderZone> zones) {
    clear();
    drag_ = std::move(drag);
    zones_ = std::move(zones);
    drop_ = planTrackDrop(drag_, drag_.dragged, {}); // where the rows are now
}

int TrackDropPreview::aim(float pointer, int computed) {
    onto_ = {};
    for (const auto& zone : zones_)
        if (zone.y.contains(pointer))
            onto_ = zone.folder;
    return onto_.isValid() ? drag_.dragged : computed;
}

void TrackDropPreview::update(int insertion) {
    if (insertion == seenInsertion_ && onto_ == seenOnto_)
        return;
    seenInsertion_ = insertion;
    seenOnto_ = onto_;
    const int ownDepth = planTrackDrop(drag_, drag_.dragged, {}).depth;
    drop_ = planTrackDrop(drag_, insertion, onto_);
    Look look;
    look.shift = static_cast<float>(drop_.depth - ownDepth);
    look.onto = onto_.isValid() ? 1.0f : 0.0f;
    if (drop_.folder.isValid())
        look.lit[drop_.folder.value] = 1.0f;
    easeTo(std::move(look));
}

void TrackDropPreview::release() {
    now_.shift = 0.0f;
    easeTo({});
}

void TrackDropPreview::abort() { easeTo({}); }

void TrackDropPreview::clear() {
    driver_.stop(updater_);
    from_ = now_ = target_ = {};
    drag_ = {};
    zones_.clear();
    drop_ = {};
    onto_ = seenOnto_ = {};
    seenInsertion_ = -1;
    setVisible(false);
}

bool TrackDropPreview::holds(synth::TrackId track) const {
    const int at = synth::rowIndexOf(drag_.rows, track);
    if (at < 0 || drag_.dragged < 0)
        return false;
    const auto held = drag_.shown[static_cast<size_t>(drag_.dragged)];
    return track == held || synth::isInsideFolder(drag_.rows, drag_.rows[static_cast<size_t>(at)], held);
}

float TrackDropPreview::litAmount(synth::TrackId folder) const {
    const auto it = now_.lit.find(folder.value);
    return it == now_.lit.end() ? 0.0f : it->second;
}

void TrackDropPreview::place(juce::Rectangle<int> area) {
    setBounds(area);
    if (isVisible())
        toFront(false);
    if (!now_.lit.empty())
        repaint();
}

void TrackDropPreview::paint(juce::Graphics& g) {
    if (rowBoundsOf == nullptr)
        return;
    const auto accent = synth::theme::themeOf(*this).colors.accent;
    for (const auto& [id, amount] : now_.lit) {
        const auto row = rowBoundsOf(synth::TrackId{id}).toFloat();
        if (row.isEmpty() || amount <= 0.0f)
            continue;
        g.setColour(accent.withAlpha(0.14f * amount));
        g.fillRoundedRectangle(row.reduced(1.0f), kDropRingRadius);
        g.setColour(accent.withMultipliedAlpha(amount));
        g.drawRoundedRectangle(row.reduced(1.0f), kDropRingRadius, 2.0f);
    }
}

// From how everything looks right now, so a change half way through the last one bends instead of jumping.
void TrackDropPreview::easeTo(Look target) {
    for (const auto& [id, amount] : now_.lit)
        target.lit.emplace(id, 0.0f); // a folder that was lit goes out
    for (const auto& [id, amount] : target.lit)
        now_.lit.emplace(id, 0.0f);
    from_ = now_;
    target_ = std::move(target);
    setVisible(true);
    if (!FadeVisibility::canAnimateIn(getParentComponent()) || prefersReducedMotion()) {
        land();
        return;
    }
    driver_.start(updater_, kDropPreviewMs, easeOutCubic, [this](float t) { frame(t); }, [this] { land(); });
}

void TrackDropPreview::frame(float t) {
    const auto mix = [t](float from, float to) { return from + (to - from) * t; };
    now_.shift = mix(from_.shift, target_.shift);
    now_.onto = mix(from_.onto, target_.onto);
    for (auto& [id, amount] : now_.lit)
        amount = mix(from_.lit[id], target_.lit[id]);
    changed();
}

void TrackDropPreview::land() {
    driver_.stop(updater_);
    now_ = target_;
    for (auto it = now_.lit.begin(); it != now_.lit.end();)
        it = it->second <= 0.0f ? now_.lit.erase(it) : std::next(it);
    changed();
}

void TrackDropPreview::changed() {
    repaint();
    if (onFrame)
        onFrame();
}

} // namespace synth::ui
