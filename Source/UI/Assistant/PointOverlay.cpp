#include "UI/Assistant/PointOverlay.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"
#include <algorithm>
#include <limits>

namespace synth::ui {

// Concern: the look and the pointer and keys of Point mode -- the frame and hint, the dashed box, the candidate stepped
// with the keys, and the numbered outlines that follow their parts. What a box means is the app's (callbacks).

namespace {
constexpr float kFrame = 2.0f;
constexpr float kDash = 1.5f;
constexpr float kBoxCorner = 6.0f;
constexpr float kFill = 0.08f;
constexpr int kBadge = 20;
constexpr int kOutlinePad = kBadge / 2 + 2; // room around a box for the badge on its corner
constexpr int kDragSlop = 4;
constexpr int kHintMs = 1500;
constexpr int kFollowHz = 10;
constexpr double kBadgeGrowMs = 160.0;
constexpr float kBadgeFrom = 0.8f;

void dashedBox(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour accent) {
    juce::Path outline;
    outline.addRoundedRectangle(box, kBoxCorner);
    juce::Path dashed;
    const float dashes[] = {6.0f, 4.0f};
    juce::PathStrokeType(kDash).createDashedStroke(dashed, outline, dashes, 2);
    g.setColour(accent.withAlpha(kFill));
    g.fillRoundedRectangle(box, kBoxCorner);
    g.setColour(accent);
    g.fillPath(dashed);
}
} // namespace

/** The frame and the hint tab, faded in and out with the mode. */
class PointOverlay::ModeLayer : public juce::Component {
public:
    explicit ModeLayer(PointOverlay& owner)
        : owner_(owner) {
        setInterceptsMouseClicks(false, false);
        setComponentID("aiPointFrame");
        setVisible(false);
    }
    void paint(juce::Graphics& g) override {
        const auto& colours = synth::theme::themeOf(*this).colors;
        g.setColour(colours.accent);
        g.drawRect(getLocalBounds().toFloat().reduced(kFrame * 0.5f), kFrame);
        const juce::Font font(juce::FontOptions(12.0f, juce::Font::bold));
        const int width = juce::GlyphArrangement::getStringWidthInt(font, owner_.hint()) + 24;
        const auto tab = juce::Rectangle<float>((float)(getWidth() - width) * 0.5f, kFrame, (float)width, 22.0f);
        juce::Path shape;
        shape.addRoundedRectangle(tab.getX(), tab.getY(), tab.getWidth(), tab.getHeight(), 8.0f, 8.0f, false, false,
                                  true, true);
        g.fillPath(shape);
        g.setColour(colours.bg0);
        g.setFont(font);
        g.drawText(owner_.hint(), tab.toNearestInt(), juce::Justification::centred, false);
    }
    FadeVisibility fade{this};

private:
    PointOverlay& owner_;
};

/** One point's outline: the dashed box around what it covers and the numbered badge on its top-right corner. */
class PointOutline : public juce::Component {
public:
    explicit PointOutline(int pointNumber)
        : number(pointNumber) {
        setInterceptsMouseClicks(false, false);
        setComponentID("aiPointOutline:" + juce::String(pointNumber));
        setTitle("Point " + juce::String(pointNumber));
        setVisible(false);
    }
    void paint(juce::Graphics& g) override {
        const auto& colours = synth::theme::themeOf(*this).colors;
        const auto box = getLocalBounds().reduced(kOutlinePad).toFloat();
        dashedBox(g, box, colours.accent);
        const float size = (float)kBadge * badge;
        const juce::Rectangle<float> disc(box.getRight() - size * 0.5f, box.getY() - size * 0.5f, size, size);
        g.setColour(colours.accent);
        g.fillEllipse(disc);
        g.setColour(colours.bg0);
        g.setFont(juce::Font(juce::FontOptions(12.0f * badge, juce::Font::bold)));
        g.drawText(juce::String(number), disc, juce::Justification::centred, false);
    }
    // The badge grows from 80% to its size; under Reduce Motion, Off or off screen it is whole at once.
    void growBadge() {
        badge = 1.0f;
        if (!FadeVisibility::canAnimateIn(getParentComponent()) || prefersReducedMotion())
            return;
        badge = kBadgeFrom;
        grow.start(updater, kBadgeGrowMs, easeOutCubic, [this](float t) {
            badge = kBadgeFrom + (1.0f - kBadgeFrom) * t;
            repaint();
        });
    }

    int number = 0;
    bool sent = false;
    bool leaving = false;
    bool offscreen = false;
    juce::Rectangle<int> area; // in the overlay's parent
    float badge = 1.0f;
    FadeVisibility fade{this};
    juce::VBlankAnimatorUpdater updater{this};
    AnimationDriver grow;
};

/** Hears the pointer over everything in the host (the outlines take no clicks), to note which outline it is in. */
class PointOverlay::HostWatch : public juce::MouseListener {
public:
    explicit HostWatch(PointOverlay& owner)
        : owner_(owner) {}
    void mouseMove(const juce::MouseEvent& e) override { note(e); }
    void mouseEnter(const juce::MouseEvent& e) override { note(e); }
    void mouseDrag(const juce::MouseEvent& e) override { note(e); }
    void mouseExit(const juce::MouseEvent& e) override {
        if (owner_.host_.getComponentAt(owner_.host_.getLocalPoint(e.eventComponent, e.getPosition())) == nullptr)
            owner_.hoverAt({-1, -1});
    }

private:
    void note(const juce::MouseEvent& e) {
        owner_.hoverAt(owner_.host_.getLocalPoint(e.eventComponent, e.getPosition()));
    }
    PointOverlay& owner_;
};

PointOverlay::PointOverlay(juce::Component& host, Callbacks callbacks)
    : host_(host)
    , callbacks_(std::move(callbacks))
    , layer_(std::make_unique<ModeLayer>(*this))
    , watch_(std::make_unique<HostWatch>(*this)) {
    setComponentID("aiPointOverlay");
    setTitle("Point at something");
    setWantsKeyboardFocus(true);
    setInterceptsMouseClicks(true, false);
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    addChildComponent(*layer_);
    layer_->fade.onHidden = [this] { setVisible(active_ || !outlines_.empty()); };
    restHint();
    host_.addChildComponent(*this);
    host_.addMouseListener(watch_.get(), true);
    host_.addComponentListener(this);
    place();
}

PointOverlay::~PointOverlay() {
    host_.removeMouseListener(watch_.get());
    host_.removeComponentListener(this);
    for (auto& other : watched_)
        if (other != nullptr)
            other->removeComponentListener(this);
    stopTimer();
}

void PointOverlay::watch(juce::Component& other) {
    other.addComponentListener(this);
    watched_.emplace_back(&other);
    place();
}

void PointOverlay::place() {
    auto area = callbacks_.workArea ? callbacks_.workArea() : host_.getLocalBounds();
    if (area == getBounds())
        return;
    setBounds(area);
    layer_->setBounds(getLocalBounds());
    for (auto& outline : outlines_)
        outline->setBounds(outline->area.translated(-getX(), -getY()).expanded(kOutlinePad));
}

void PointOverlay::restHint() {
    hint_ = juce::String(juce::CharPointer_UTF8("Point: drag a box over anything \xc2\xb7 Esc leaves"));
    layer_->repaint();
}

void PointOverlay::say(const juce::String& text) {
    hint_ = text;
    layer_->repaint();
    const int serial = ++hintSerial_;
    juce::Component::SafePointer<PointOverlay> safe(this);
    juce::Timer::callAfterDelay(kHintMs, [safe, serial] {
        if (safe != nullptr && safe->hintSerial_ == serial)
            safe->restHint();
    });
}

void PointOverlay::start() {
    if (active_)
        return;
    active_ = true;
    before_ = juce::Component::getCurrentlyFocusedComponent();
    candidates_.clear();
    candidate_ = -1;
    ++hintSerial_;
    restHint();
    place();
    setVisible(true);
    toFront(false);
    layer_->fade.setShown(true);
    grabKeyboardFocus();
    juce::AccessibilityHandler::postAnnouncement(
        "Point mode. Drag a box over anything, or Tab to a part and press Return. Escape leaves.",
        juce::AccessibilityHandler::AnnouncementPriority::medium);
    if (callbacks_.activeChanged)
        callbacks_.activeChanged(true);
}

void PointOverlay::leave() {
    if (!active_)
        return;
    active_ = false;
    dragging_ = false;
    showCandidate(nullptr);
    candidates_.clear();
    ++hintSerial_;
    layer_->fade.setShown(false);
    setVisible(active_ || !outlines_.empty() || layer_->fade.isFading());
    // The keys go back to where they were; when that is gone, to nowhere in particular.
    if (hasKeyboardFocus(false)) {
        if (before_ != nullptr && before_->isShowing())
            before_->grabKeyboardFocus();
        else
            giveAwayKeyboardFocus();
    }
    before_ = nullptr;
    repaint();
    if (callbacks_.activeChanged)
        callbacks_.activeChanged(false);
}

void PointOverlay::toggle() {
    if (active_)
        leave();
    else
        start();
}

bool PointOverlay::hitTest(int x, int y) { return active_ && getLocalBounds().contains(x, y); }

void PointOverlay::paint(juce::Graphics& g) {
    if (!dragging_ || box_.isEmpty())
        return;
    dashedBox(g, box_.toFloat(), synth::theme::themeOf(*this).colors.accent);
}

void PointOverlay::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu() || !active_)
        return;
    down_ = e.getPosition();
    box_ = {down_, down_};
    dragging_ = false;
}

void PointOverlay::mouseDrag(const juce::MouseEvent& e) {
    if (!active_ || e.mods.isPopupMenu())
        return;
    const auto now = juce::Point<int>(juce::jlimit(0, juce::jmax(0, getWidth() - 1), e.x),
                                      juce::jlimit(0, juce::jmax(0, getHeight() - 1), e.y));
    const auto before = box_.expanded(2);
    box_ = juce::Rectangle<int>(down_, now);
    dragging_ = e.getDistanceFromDragStart() >= kDragSlop;
    repaint(before.getUnion(box_.expanded(2)));
}

void PointOverlay::mouseUp(const juce::MouseEvent& e) {
    if (!active_ || e.mods.isPopupMenu())
        return;
    const bool wasDrag = dragging_;
    const auto box = box_.translated(getX(), getY());
    const auto at = e.getPosition() + getPosition();
    dragging_ = false;
    repaint();
    if (callbacks_.pick == nullptr)
        return;
    finishPick(wasDrag ? callbacks_.pick(box, std::nullopt) : callbacks_.pick({at, at}, at));
}

void PointOverlay::finishPick(PickResult result) {
    showCandidate(nullptr);
    candidate_ = -1;
    if (result == PickResult::nothing)
        say("Nothing there to point at");
    else if (result == PickResult::full)
        say("Up to three per message");
    else
        restHint();
}

juce::MouseListener& PointOverlay::hostListener() { return *watch_; }

juce::Component* PointOverlay::componentBeneath(juce::Point<int> inHost) {
    for (int i = host_.getNumChildComponents() - 1; i >= 0; --i) {
        auto* child = host_.getChildComponent(i);
        const auto local = inHost - child->getPosition();
        if (child == this || !child->isVisible() || !child->getLocalBounds().contains(local) ||
            !child->hitTest(local.x, local.y))
            continue;
        auto* deepest = child->getComponentAt(local);
        return deepest != nullptr ? deepest : child;
    }
    return nullptr;
}

void PointOverlay::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    // The view under the box scrolls and zooms as it always does; the outlines follow it.
    if (auto* target = componentBeneath(e.getPosition() + getPosition()))
        target->mouseWheelMove(e.getEventRelativeTo(target), wheel);
}

bool PointOverlay::keyPressed(const juce::KeyPress& key) {
    if (!active_)
        return false;
    const auto mods = key.getModifiers();
    if (key.isKeyCode(juce::KeyPress::escapeKey)) {
        leave();
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::tabKey) ||
        (!mods.isAnyModifierKeyDown() &&
         (key.isKeyCode(juce::KeyPress::rightKey) || key.isKeyCode(juce::KeyPress::leftKey)))) {
        const bool backwards = mods.isShiftDown() || key.isKeyCode(juce::KeyPress::leftKey);
        step(backwards ? -1 : 1);
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::returnKey)) {
        if (candidate_ >= 0 && candidate_ < (int)candidates_.size() && callbacks_.pickCandidate) {
            const auto picked = candidates_[(size_t)candidate_];
            finishPick(callbacks_.pickCandidate(picked));
        }
        return true;
    }
    return false;
}

void PointOverlay::focusLost(FocusChangeType) { showCandidate(nullptr); }

void PointOverlay::step(int direction) {
    if (callbacks_.candidates)
        candidates_ = callbacks_.candidates(before_);
    if (candidates_.empty())
        return;
    const int count = (int)candidates_.size();
    candidate_ = candidate_ < 0 ? (direction > 0 ? 0 : count - 1) : (candidate_ + direction + count) % count;
    showCandidate(&candidates_[(size_t)candidate_]);
}

void PointOverlay::showCandidate(const Candidate* candidate) {
    if (callbacks_.candidateLit)
        callbacks_.candidateLit(candidate);
    if (candidate != nullptr)
        juce::AccessibilityHandler::postAnnouncement(candidate->name + ", " + candidate->kind,
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
}

juce::String PointOverlay::candidateName() const {
    return candidate_ >= 0 && candidate_ < (int)candidates_.size() ? candidates_[(size_t)candidate_].name
                                                                   : juce::String();
}

// ---- outlines

PointOutline* PointOverlay::find(int number) const {
    for (const auto& outline : outlines_)
        if (outline->number == number && !outline->leaving)
            return outline.get();
    return nullptr;
}

void PointOverlay::addOutline(int number, juce::Rectangle<int> area) {
    if (auto* old = find(number))
        dropOutline(*old);
    auto outline = std::make_unique<PointOutline>(number);
    outline->area = area;
    addChildComponent(*outline);
    outline->setBounds(area.translated(-getX(), -getY()).expanded(kOutlinePad));
    auto* raw = outline.get();
    outlines_.push_back(std::move(outline));
    setVisible(true);
    raw->fade.setShown(true);
    raw->growBadge();
    syncTimer();
}

void PointOverlay::dropOutline(PointOutline& outline) {
    outline.leaving = true;
    outline.fade.setShown(false);
    if (!outline.fade.isFading()) { // landed at once (no animation): nothing more will call back
        outlines_.erase(
            std::remove_if(outlines_.begin(), outlines_.end(), [&](const auto& o) { return o.get() == &outline; }),
            outlines_.end());
        return;
    }
    juce::Component::SafePointer<PointOverlay> safe(this);
    auto* raw = &outline;
    outline.fade.onHidden = [safe, raw] {
        if (safe == nullptr)
            return;
        juce::MessageManager::callAsync([safe, raw] {
            if (safe == nullptr)
                return;
            safe->outlines_.erase(std::remove_if(safe->outlines_.begin(), safe->outlines_.end(),
                                                 [raw](const auto& o) { return o.get() == raw; }),
                                  safe->outlines_.end());
            safe->syncTimer();
            safe->setVisible(safe->active_ || !safe->outlines_.empty() || safe->layer_->fade.isFading());
        });
    };
}

void PointOverlay::removeOutline(int number) {
    if (auto* outline = find(number))
        dropOutline(*outline);
    syncTimer();
    setVisible(active_ || !outlines_.empty() || layer_->fade.isFading());
}

void PointOverlay::markSent() {
    for (auto& outline : outlines_)
        outline->sent = true;
}

void PointOverlay::clearSent() {
    std::vector<PointOutline*> sent;
    for (auto& o : outlines_)
        if (o->sent && !o->leaving)
            sent.push_back(o.get());
    for (auto* outline : sent)
        dropOutline(*outline);
    syncTimer();
    setVisible(active_ || !outlines_.empty() || layer_->fade.isFading());
}

void PointOverlay::clearOutlines() {
    std::vector<PointOutline*> all;
    for (auto& o : outlines_)
        if (!o->leaving)
            all.push_back(o.get());
    for (auto* outline : all)
        dropOutline(*outline);
    syncTimer();
    setVisible(active_ || !outlines_.empty() || layer_->fade.isFading());
}

int PointOverlay::outlineCount() const {
    return (int)std::count_if(outlines_.begin(), outlines_.end(), [](const auto& o) { return !o->leaving; });
}

int PointOverlay::sentOutlineCount() const {
    return (int)std::count_if(outlines_.begin(), outlines_.end(), [](const auto& o) { return !o->leaving && o->sent; });
}

float PointOverlay::badgeScale(int number) const {
    const auto* outline = find(number);
    return outline != nullptr ? outline->badge : 0.0f;
}

void PointOverlay::syncTimer() {
    // The follow timer runs only while an outline is up; a part that moved with the view takes its outline along.
    const bool want = std::any_of(outlines_.begin(), outlines_.end(), [](const auto& o) { return !o->leaving; });
    if (want && !isTimerRunning())
        startTimerHz(kFollowHz);
    else if (!want)
        stopTimer();
}

void PointOverlay::timerCallback() {
    for (auto& outline : outlines_) {
        if (outline->leaving || !callbacks_.outlineArea)
            continue;
        const auto area = callbacks_.outlineArea(outline->number);
        const bool away = area.isEmpty();
        if (away != outline->offscreen) {
            outline->offscreen = away;
            outline->fade.setShown(!away);
        }
        if (away || area == outline->area)
            continue; // repaint only when an area changed
        outline->area = area;
        outline->setBounds(area.translated(-getX(), -getY()).expanded(kOutlinePad));
        outline->repaint();
    }
}

void PointOverlay::hoverAt(juce::Point<int> inHost) {
    int found = 0;
    int best = std::numeric_limits<int>::max();
    for (const auto& outline : outlines_) {
        if (outline->leaving || outline->offscreen || !outline->area.contains(inHost))
            continue;
        const int size = outline->area.getWidth() * outline->area.getHeight();
        if (size < best) {
            best = size;
            found = outline->number;
        }
    }
    if (found == hovered_)
        return;
    hovered_ = found;
    if (callbacks_.outlineHover)
        callbacks_.outlineHover(found);
}

} // namespace synth::ui
