// PianoRollVelocityLane — construction, the host seam, and the strip's vertical mapping. Gestures
// live in PianoRollVelocityLaneGestures.cpp and painting in PianoRollVelocityLanePainting.cpp.

#include "PianoRollVelocityLane.h"
#include "Timeline/MidiControllers.h"

#include "UI/Chrome/ShortcutHint/ShortcutHintLayout.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLaneEditor.h"
#include "VelocityLaneMath.h"
#include <algorithm>

namespace synth::ui {

namespace {
// Room above velocity 127's head and below velocity 1's, so neither head is clipped by the strip's
// edge (the top edge also carries the separator line and the PanelResizeHandle::kHeight strip, so
// a 127 head, radius 3, sits just below it).
constexpr float kPlotTopPad = 8.0f;
constexpr float kPlotBottomPad = 4.0f;
constexpr float kHeadRoom = 4.0f; // a head's radius (3) and a pixel, clear of the plot's edge
} // namespace

PianoRollVelocityLane::PianoRollVelocityLane() {
    setComponentID("pianoRollVelocityLane");
    setOpaque(true); // paint() starts with a full-bounds fill
    // Takes focus on a press so Escape reaches keyPressed mid-drag; every other key falls through
    // to the roll, so the roll's own shortcuts keep working after a click in the strip.
    setWantsKeyboardFocus(true);
    setTitle("Velocity strip");
    setDescription(
        "Drag a stick to set a note's velocity; the Set box in the header edits the selected notes from the keyboard");
    // Added last so it wins the hit test over the top of the plot it overlaps.
    addAndMakeVisible(resizeHandle_);
    resizeHandle_.onResize = [this](int desired) {
        if (host_.onResizeRequest)
            host_.onResizeRequest(desired);
    };
    resizeHandle_.onResizeCommitted = [this](int desired) {
        if (host_.onResizeCommitted)
            host_.onResizeCommitted(desired);
    };
    // The roll colours its notes by velocity too, so a glide frame repaints the roll as well as the strip.
    velocityTween_.onDirty = [this](juce::Rectangle<int>) {
        repaint();
        if (auto* roll = getParentComponent())
            roll->repaint();
    };
}

PianoRollVelocityLane::~PianoRollVelocityLane() { fade_.stop(vblank_); }

namespace {
KeyedPointTween::Key velocityKey(synth::NoteId id) { return static_cast<KeyedPointTween::Key>(id.value); }
} // namespace

void PianoRollVelocityLane::syncVelocities(const std::vector<synth::MidiNote>& notes, bool restored) {
    std::map<synth::NoteId, int> next;
    for (const auto& note : notes) {
        const auto id = note.id;
        const int velocity = note.velocity;
        next[id] = velocity;
        const auto old = restingVelocity_.find(id);
        if (old == restingVelocity_.end() || old->second == velocity)
            continue; // a new note grows in with the grid; an unchanged one keeps any glide it is in
        const auto key = velocityKey(id);
        if (restored)
            velocityTween_.retarget(key, velocityTween_.drawnAt(key, {static_cast<float>(old->second), 0.0f}),
                                    {static_cast<float>(velocity), 0.0f}, true);
        else
            velocityTween_.erase(key); // a live edit follows the pointer
    }
    for (const auto& [id, velocity] : restingVelocity_)
        if (next.count(id) == 0)
            velocityTween_.erase(velocityKey(id));
    restingVelocity_ = std::move(next);
}

int PianoRollVelocityLane::drawnVelocity(synth::NoteId id, int velocity) const {
    return juce::jlimit(
        velocitylane::kMinVelocity, velocitylane::kMaxVelocity,
        static_cast<int>(std::lround(velocityTween_.drawnAt(velocityKey(id), {static_cast<float>(velocity), 0.0f}).x)));
}

float PianoRollVelocityLane::velocityAlpha(synth::NoteId id) const { return velocityTween_.alphaFor(velocityKey(id)); }

void PianoRollVelocityLane::resized() {
    resizeHandle_.setBounds(0, 0, getWidth(), PanelResizeHandle::kHeight);
    if (controller_ != nullptr)
        controller_->setBounds(getLocalBounds());
}

void PianoRollVelocityLane::syncController() {
    if (controller_ != nullptr)
        controller_->sync();
}

juce::String PianoRollVelocityLane::shownLaneName() const {
    return showsController() ? synth::controllerTitle(controller_->shownController()) : juce::String("Velocity");
}

juce::Component& PianoRollVelocityLane::plotStop() noexcept {
    if (showsController())
        return controller_->curveEditor();
    return *this;
}

PanelResizeHandle& PianoRollVelocityLane::getResizeHandle() noexcept { return resizeHandle_; }
float PianoRollVelocityLane::getReadoutOpacity() const noexcept { return readoutOpacity_; }

void PianoRollVelocityLane::setHost(Host host) {
    host_ = std::move(host);
    if (controller_ != nullptr || host_.view == nullptr || host_.snapSource == nullptr)
        return;
    controller_ = std::make_unique<PianoRollControllerLane>(*host_.view, *host_.snapSource);
    controller_->setContextProvider(host_.controllerContext);
    controller_->onViewScrolled = host_.onViewScrolled;
    controller_->onShownChanged = [this] {
        setTitle(showsController() ? synth::controllerTitle(controller_->shownController()) + " strip"
                                   : juce::String("Velocity strip"));
        repaint();
    };
    addAndMakeVisible(*controller_);
    resizeHandle_.toFront(false); // the top edge stays draggable over the curve
    resized();
}

bool PianoRollVelocityLane::isGestureActive() const noexcept { return gesture_ != Gesture::None; }
PianoRollVelocityLane::Gesture PianoRollVelocityLane::getGesture() const noexcept { return gesture_; }
synth::NoteId PianoRollVelocityLane::getReadoutNote() const noexcept { return readout_; }

juce::Rectangle<float> PianoRollVelocityLane::plotRect() const {
    const auto bounds = getLocalBounds().toFloat();
    const float inset = std::floor(focusRingInset(synth::theme::themeOf(*this)));
    return bounds.getHeight() > 2.0f * inset + 2.0f * kHeadRoom ? bounds.reduced(inset) : bounds;
}

// A head keeps kHeadRoom clear of the plot's edge, which is itself inside the focus ring's band.
float PianoRollVelocityLane::plotTop() const noexcept { return std::max(kPlotTopPad, plotRect().getY() + kHeadRoom); }
float PianoRollVelocityLane::plotBottom() const noexcept {
    return std::max(plotTop() + 1.0f,
                    std::min((float)getHeight() - kPlotBottomPad, plotRect().getBottom() - kHeadRoom));
}

float PianoRollVelocityLane::yForVelocity(int velocity) const noexcept {
    return velocitylane::yForVelocity(velocity, plotTop(), plotBottom());
}

int PianoRollVelocityLane::velocityForY(float y) const noexcept {
    return velocitylane::velocityForY(y, plotTop(), plotBottom());
}

// The readout note changes only here. The value fades in when it appears (nothing -> a stick) and
// out when it goes (a stick -> nothing); hovering from one stick straight to another just moves the
// label at its current opacity. Both fades retarget from the CURRENT opacity, so a quick re-hover
// mid-fade never snaps. Headless (not showing) there is nothing to animate against: it lands at once.
void PianoRollVelocityLane::setReadout(synth::NoteId next) {
    if (next == readout_)
        return;
    const bool appeared = !readout_.isValid() && next.isValid();
    const bool vanished = readout_.isValid() && !next.isValid();
    readout_ = next;
    if (appeared)
        fadeReadoutIn();
    else if (vanished)
        fadeReadoutOut();
}

void PianoRollVelocityLane::fadeReadoutIn() {
    if (!isShowing()) {
        fade_.stop(vblank_);
        setReadoutOpacity(1.0f);
        return;
    }
    const float from = readoutOpacity_;
    fade_.start(vblank_, hint::resumeDurationMs(from, kReadoutFadeInMs), easeOutCubic,
                [this, from](float e) { setReadoutOpacity(hint::tweenUp(from, e)); });
}

void PianoRollVelocityLane::fadeReadoutOut() {
    if (!isShowing() || readoutOpacity_ <= 0.0f) {
        fade_.stop(vblank_);
        setReadoutOpacity(0.0f);
        return;
    }
    const float from = readoutOpacity_;
    fade_.start(vblank_, kReadoutFadeOutMs, easeInCubic,
                [this, from](float e) { setReadoutOpacity(hint::tweenDown(from, e)); });
}

// Repaints the whole strip (64 px tall by default) rather than the union of the old and new box
// rects: the box rides a moving stick head, and one small fixed-height repaint per VBlank is cheap.
void PianoRollVelocityLane::setReadoutOpacity(float value) {
    readoutOpacity_ = juce::jlimit(0.0f, 1.0f, value);
    if (readoutOpacity_ <= 0.0f && !readout_.isValid())
        shown_.reset(); // fully faded out: nothing left to keep painting
    repaint();
}

int PianoRollVelocityLane::gutterWidth() const { return host_.gutterWidth ? host_.gutterWidth() : 0; }

std::vector<PianoRollVelocityLane::Stick> PianoRollVelocityLane::currentSticks() const {
    return host_.sticks && !showsController() ? host_.sticks() : std::vector<Stick>{};
}

} // namespace synth::ui
