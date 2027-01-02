// ClipFadeGainHandlesShapes.cpp
//
// The preset fade shapes: their menu, what a right-click counts as a fade, and setting one. A preset is only a value of
// the fade's one curve (Clip::fadeInCurve / fadeOutCurve), so the curve dot and the curve keys carry on from it.

#include "ClipFadeGainHandles.h"

#include "Timeline/FadeCurve.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include <cmath>

namespace synth::ui {

namespace {
struct Shape {
    const char* name;
    double curve;
};

// synth::fadeCurveGain measures from the fade's silent end: a positive curve rises fast out of silence. A fade out's
// silent end is its last instant, so in clip time the same sign holds loud and drops late, a slow start. Each list is
// named by what happens in time, and its percentages are the ones the curve readout shows.
constexpr Shape kFadeInShapes[] = {{"Straight", 0.0},
                                   {"Fast start", 0.6},
                                   {"Slow start", -0.6},
                                   {"Gentle fast (+25%)", 0.25},
                                   {"Gentle slow (-25%)", -0.25}};
constexpr Shape kFadeOutShapes[] = {{"Straight", 0.0},
                                    {"Fast start", -0.6},
                                    {"Slow start", 0.6},
                                    {"Gentle fast (-25%)", -0.25},
                                    {"Gentle slow (+25%)", 0.25}};
} // namespace

std::optional<ClipFadeGainHandles::FadeRef> ClipFadeGainHandles::fadeAt(juce::Point<int> pos) const {
    auto ids = shownClips();
    if (const auto under = host_.clipUnder(pos); under.isValid())
        ids.push_back(under);
    for (const auto id : ids) {
        const auto* clip = clipWithHandles(id);
        if (clip == nullptr)
            continue;
        const auto rect = host_.clipRect(id);
        const auto rects = rectsAt(*clip, rect, pos);
        if (!rects.shown)
            continue;
        const auto handle = handleAt(rects, pos);
        if (handle == Handle::FadeIn || handle == Handle::CurveIn)
            return FadeRef{id, true};
        if (handle == Handle::FadeOut || handle == Handle::CurveOut)
            return FadeRef{id, false};
        if (!rect.contains(pos))
            continue;
        const auto values = valuesFor(*clip);
        const auto body = rect.reduced(1);
        const auto aboveSlope = [&](double px, double fromSilentEnd, double curve) {
            return px > 0.0 && fromSilentEnd < px &&
                   pos.y < body.getBottom() - synth::fadeCurveGain(fromSilentEnd / px, curve) * body.getHeight();
        };
        const double ppb = host_.pixelsPerBeat();
        if (aboveSlope(values.fadeInBeats * ppb, pos.x - body.getX(), values.fadeInCurve))
            return FadeRef{id, true};
        if (aboveSlope(values.fadeOutBeats * ppb, body.getRight() - pos.x, values.fadeOutCurve))
            return FadeRef{id, false};
    }
    return std::nullopt;
}

juce::PopupMenu ClipFadeGainHandles::buildShapeMenu(synth::ClipId id, bool fadeIn) {
    juce::PopupMenu menu;
    const auto* clip = clipWithHandles(id);
    if (clip == nullptr)
        return menu;
    const bool hasFade = (fadeIn ? clip->fadeInBeats : clip->fadeOutBeats) > 0.0;
    const double current = fadeIn ? clip->fadeInCurve : clip->fadeOutCurve;
    // The menu may outlive its surface; the handles live exactly as long as it does.
    const juce::Component::SafePointer<juce::Component> alive(&host_.surface());
    for (const auto& shape : fadeIn ? kFadeInShapes : kFadeOutShapes) {
        juce::PopupMenu::Item item(shape.name);
        item.setEnabled(hasFade);
        item.setTicked(std::abs(current - shape.curve) < kCurveStep / 2);
        item.action = [this, alive, id, fadeIn, curve = shape.curve] {
            if (alive != nullptr)
                setShape(id, fadeIn, curve);
        };
        menu.addItem(std::move(item));
    }
    return menu;
}

void ClipFadeGainHandles::addShapeMenus(juce::PopupMenu& menu, synth::ClipId id) {
    const auto* clip = clipWithHandles(id);
    if (clip == nullptr)
        return;
    menu.addSubMenu("Fade in shape", buildShapeMenu(id, true), clip->fadeInBeats > 0.0);
    menu.addSubMenu("Fade out shape", buildShapeMenu(id, false), clip->fadeOutBeats > 0.0);
}

void ClipFadeGainHandles::showShapeMenu(synth::ClipId id, bool fadeIn) {
    auto menu = buildShapeMenu(id, fadeIn);
    if (showMenu_)
        showMenu_(menu);
    else
        menu.showMenuAsync(contextMenuOptionsAtPointer());
}

bool ClipFadeGainHandles::openShapeMenu(juce::Point<int> pos) {
    const auto fade = fadeAt(pos);
    if (!fade)
        return false;
    if (!host_.isSelected(fade->clip))
        host_.clicked(fade->clip);
    host_.surface().repaint();
    showShapeMenu(fade->clip, fade->fadeIn);
    return true;
}

bool ClipFadeGainHandles::setShape(synth::ClipId id, bool fadeIn, double curve) {
    const auto* clip = clipWithHandles(id);
    if (clip == nullptr || host_.editRefused(id))
        return false;
    auto values = Values::of(*clip);
    (fadeIn ? values.fadeInCurve : values.fadeOutCurve) = curve;
    if (values == Values::of(*clip))
        return false;
    easeClip_ = id; // before the commit: the document's refresh syncs the glide from inside it
    commit(id, values);
    host_.surface().repaint();
    return true;
}

} // namespace synth::ui
