// RestoredColourGlide.cpp -- see RestoredColourGlide.h. The tween, restore watch and undo pointer live here so the
// header stays out of the wide include graph.
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "AppUndoManager.h"
#include "UI/Layout/KeyGlide/ColourPick.h"
#include "UI/Layout/KeyGlide/KeyedColourTween.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include <map>

namespace synth::ui {

namespace {
bool& animateOffScreenForTest() noexcept {
    static bool on = false;
    return on;
}
} // namespace

struct RestoredColourGlide::Impl {
    explicit Impl(juce::Component& component)
        : owner(component)
        , tween(component) {
        ColourPick::takeSince(pickSeen); // level: a pick made before this surface existed is not one to it
    }
    void dirty() {
        if (tween.onDirty)
            tween.onDirty(owner.getLocalBounds());
        else
            owner.repaint();
    }
    juce::Component& owner;
    KeyedColourTween tween;
    std::map<Key, std::pair<juce::Colour, float>> followed; // from, progress
    RestoreWatch watch;
    int pickSeen = ColourPick::kNeverLooked;
    AppUndoManager* undo = nullptr;
};

RestoredColourGlide::RestoredColourGlide(juce::Component& owner)
    : impl_(std::make_unique<Impl>(owner)) {}
RestoredColourGlide::~RestoredColourGlide() = default;
RestoredColourGlide::RestoredColourGlide(RestoredColourGlide&&) noexcept = default;
RestoredColourGlide& RestoredColourGlide::operator=(RestoredColourGlide&&) noexcept = default;

void RestoredColourGlide::setUndoManager(AppUndoManager* undo) {
    impl_->undo = undo;
    impl_->watch = RestoreWatch(undo != nullptr ? undo->getRestoreSerial() : 0);
}

bool RestoredColourGlide::takeRestore() {
    const bool picked =
        ColourPick::takeSince(impl_->pickSeen); // both are taken every sync: a skipped one would answer a later one
    const bool restored =
        impl_->undo != nullptr && impl_->watch.take(impl_->undo->isRestoring(), impl_->undo->getRestoreSerial());
    return picked || restored;
}

void RestoredColourGlide::note(Key key, juce::Colour was, juce::Colour now, bool restored) {
    if (was == now)
        return;
    auto& tween = impl_->tween;
    tween.forceAnimateForTest(animateOffScreenForTest());
    if (!restored && !ColourPick::isPicking()) {
        tween.erase(key);
        return;
    }
    // Closing the picker writes the old colour and the picked one again in one call: a surface already drawn in its
    // target has nothing to ease.
    const auto drawnNow = tween.drawnAt(key, TweenColour::from(was));
    if (drawnNow.toColour() == now)
        tween.erase(key);
    else
        tween.retarget(key, drawnNow, TweenColour::from(now));
}

void RestoredColourGlide::glideFrom(Key key, juce::Colour from, juce::Colour now) {
    auto& tween = impl_->tween;
    tween.forceAnimateForTest(animateOffScreenForTest());
    if (from != now)
        tween.retarget(key, TweenColour::from(from), TweenColour::from(now));
}

void RestoredColourGlide::forget(Key key) { impl_->tween.erase(key); }

void RestoredColourGlide::follow(Key key, juce::Colour from, float progress) {
    impl_->followed[key] = {from, juce::jlimit(0.0f, 1.0f, progress)};
    impl_->dirty();
}

void RestoredColourGlide::endFollow(Key key) {
    if (impl_->followed.erase(key) == 0)
        return;
    impl_->tween.erase(key); // a restore glide started under the blend must not replay
    impl_->dirty();
}

juce::Colour RestoredColourGlide::drawn(Key key, juce::Colour resting) const {
    if (const auto it = impl_->followed.find(key); it != impl_->followed.end())
        return it->second.first.interpolatedWith(resting, it->second.second);
    return impl_->tween.drawnAt(key, TweenColour::from(resting)).toColour();
}

bool RestoredColourGlide::isGliding() const noexcept { return impl_->tween.isAnimating(); }
void RestoredColourGlide::stepForTest(double ms) { impl_->tween.stepForTest(ms); }
void RestoredColourGlide::setAnimateOffScreenForTest(bool on) noexcept { animateOffScreenForTest() = on; }
void RestoredColourGlide::setOnDirty(std::function<void(juce::Rectangle<int>)> onDirty) {
    impl_->tween.onDirty = std::move(onDirty);
}

} // namespace synth::ui
