#include "UI/Layout/PopupMotion.h"
#include "UI/Chrome/AlertKeys.h"

#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/DialogMenuKeys.h"
#include "UI/Layout/DialogTooltip.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/PopoverContent.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

#include <algorithm>
#include <unordered_map>
#include <utility>
#include <vector>

namespace synth::ui {

namespace {

class DialogCloseKeys;

std::vector<DialogCloseKeys*>& closeKeyListeners() {
    static std::vector<DialogCloseKeys*> listeners;
    return listeners;
}

// Closes its dialog on Escape or Cmd+W (Ctrl+W off macOS). A top-level window only sees keys that no focused
// control, menu or text editor above it used, so those keep their own Escape. Deletes itself with the window.
class DialogCloseKeys final
    : public juce::KeyListener
    , private juce::ComponentListener {
public:
    explicit DialogCloseKeys(juce::DialogWindow& window)
        : window_(&window) {
        closeKeyListeners().push_back(this);
        window.addKeyListener(this);
        window.addComponentListener(this);
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
        if (dialog_menu_keys::handle(key, *window_))
            return true;
        if (auto* content = window_->getContentComponent(); content != nullptr && optionStepWithin(*content, key))
            return true;
        static const juce::KeyPress closeKey('w', juce::ModifierKeys::commandModifier, 0);
        if (key != juce::KeyPress(juce::KeyPress::escapeKey) && key != closeKey)
            return false;
        auto* content = window_->getContentComponent();
        return content != nullptr && closeHostingWindow(*content);
    }

    juce::DialogWindow& window() const { return *window_; }

private:
    void componentBeingDeleted(juce::Component&) override {
        std::erase(closeKeyListeners(), this);
        window_->removeKeyListener(this);
        window_->removeComponentListener(this);
        delete this;
    }

    juce::DialogWindow* window_;
};

// The control a dialog gives keyboard focus when it opens: its first focusable child, else the content itself (a panel
// that handles its own keys), else the window. A native window is key but holds no focused child until something takes
// it, so the first Tab went to the main window's old control until a click.
juce::Component* initialFocusTarget(juce::DialogWindow& dialog) {
    auto* content = dialog.getContentComponent();
    if (content == nullptr)
        return &dialog;
    if (const auto stops = focusableDescendants(*content); !stops.empty())
        return stops.front();
    return content->getWantsKeyboardFocus() ? content : &dialog;
}

// One message turn after the window is launched, when it can take focus. A dialog whose own control already holds
// focus keeps it; the window itself holding it (the OS made it key) is not a control. The dialog may be gone by then.
void focusFirstStop(juce::DialogWindow& dialog) {
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<juce::DialogWindow>(&dialog)] {
        if (safe == nullptr)
            return;
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (focused != nullptr && focused != safe.getComponent() && safe->isParentOf(focused))
            return;
        safe->toFront(true); // the native window must be the active one before a child can hold focus
        initialFocusTarget(*safe)->grabKeyboardFocus();
    });
}

} // namespace

namespace popup_motion {
void applyThemedBackground(juce::DialogWindow::LaunchOptions& options) {
    if (options.dialogBackgroundColour != juce::Colours::lightgrey)
        return;
    if (options.componentToCentreAround != nullptr) {
        options.dialogBackgroundColour =
            synth::theme::windowBackgroundFor(synth::theme::themeOf(*options.componentToCentreAround));
    } else if (auto* lf =
                   dynamic_cast<synth::theme::AppLookAndFeel*>(&juce::Desktop::getInstance().getDefaultLookAndFeel())) {
        options.dialogBackgroundColour = synth::theme::windowBackgroundFor(lf->getTheme());
    } else {
        options.dialogBackgroundColour = synth::theme::windowBackgroundFor(synth::theme::Theme{});
    }
}
} // namespace popup_motion

juce::DialogWindow* PopupMotion::launchDialog(juce::DialogWindow::LaunchOptions& options) {
    return launchDialog(options, [](juce::DialogWindow&) { return popup_motion::Style{}; });
}

juce::DialogWindow*
PopupMotion::launchDialog(juce::DialogWindow::LaunchOptions& options,
                          const std::function<popup_motion::Style(juce::DialogWindow&)>& makeStyle) {
    popup_motion::applyThemedBackground(options);
    auto* dialog = options.launchAsync();
    if (dialog != nullptr) {
        attach(*dialog, makeStyle(*dialog));
        new DialogCloseKeys(*dialog); // owns itself: deleted with the window
        dialog_tooltip::attach(*dialog);
        focusFirstStop(*dialog);
    }
    return dialog;
}

static std::vector<juce::Component::SafePointer<juce::DialogWindow>>& nonModalDialogs() {
    static std::vector<juce::Component::SafePointer<juce::DialogWindow>> dialogs;
    return dialogs;
}

static void keepAboveOwner(juce::Component& window, juce::Component* owner);

/** Shown and raised before it is attached, as launchAsync() leaves a modal dialog. */
juce::DialogWindow*
PopupMotion::launchNonModalDialog(juce::DialogWindow& dialog, juce::Component* owner,
                                  const std::function<popup_motion::Style(juce::DialogWindow&)>& makeStyle) {
    auto& open = nonModalDialogs();
    std::erase_if(open, [](const auto& d) { return d == nullptr; });
    open.emplace_back(&dialog);
    dialog.setVisible(true);
    dialog.toFront(true);
    keepAboveOwner(dialog, owner);
    attach(dialog, makeStyle(dialog));
    new DialogCloseKeys(dialog); // owns itself: deleted with the window
    dialog_tooltip::attach(dialog);
    focusFirstStop(dialog);
    return &dialog;
}

std::vector<juce::DialogWindow*> PopupMotion::openDialogsForTest() {
    std::vector<juce::DialogWindow*> windows;
    for (auto* listener : closeKeyListeners())
        windows.push_back(&listener->window());
    return windows;
}

bool PopupMotion::offerKeyToDialogForTest(juce::DialogWindow& dialog, const juce::KeyPress& key) {
    for (auto* listener : closeKeyListeners())
        if (&listener->window() == &dialog)
            return listener->keyPressed(key, nullptr);
    return false;
}

#if JUCE_MAC
// PopupMotionMac.mm: a picture of a whole native window, title bar included. `topInset` is how
// many points the picture reaches above the content area.
juce::Image captureNativeWindowImage(void* nativeView, int& topInset);
void disableNativeWindowAnimation(void* nativeView);
bool nativeWindowAnimationIsOff(void* nativeView);
bool nativeWindowIsAbove(void* upperView, void* lowerView);
void keepNativeWindowAbove(void* popupView, void* ownerView);
#endif

// The app animates popups itself; the platform's own window animation must not run on top of it.
static void disablePlatformAnimation([[maybe_unused]] juce::Component& window) {
#if JUCE_MAC
    if (auto* peer = window.getPeer())
        disableNativeWindowAnimation(peer->getNativeHandle());
#endif
}

// A press outside a popup raises the app window under it before the app hears of the press, so a popup that only
// rose when its close began was buried for the first frames: it vanished, came back, then faded. It is tied to the
// window it opened over from the moment it shows.
static void keepAboveWindowBehind([[maybe_unused]] juce::Component& window) {
#if JUCE_MAC
    auto* owner = juce::TopLevelWindow::getActiveTopLevelWindow();
    if (owner == nullptr || owner == &window || owner->getPeer() == nullptr || window.getPeer() == nullptr)
        return;
    keepNativeWindowAbove(window.getPeer()->getNativeHandle(), owner->getPeer()->getNativeHandle());
#endif
}

// A non-modal tool window stays above the window it belongs to while that one is clicked. On macOS it becomes a child
// window, which keeps the order inside the app only; elsewhere it is always-on-top.
static void keepAboveOwner(juce::Component& window, juce::Component* owner) {
    if (owner == nullptr)
        return;
    auto* top = owner->getTopLevelComponent();
#if JUCE_MAC
    if (top != nullptr && top != &window && top->getPeer() != nullptr && window.getPeer() != nullptr)
        keepNativeWindowAbove(window.getPeer()->getNativeHandle(), top->getPeer()->getNativeHandle());
#else
    if (top != nullptr && top != &window && top->isOnDesktop())
        window.setAlwaysOnTop(true);
#endif
}

namespace {

using popup_motion::Phase;

constexpr const char* kAttachedProperty = "synthPopupMotion";
// The watchdog ends a motion whose frames stopped coming, so each frame arms it again: a busy app, or a slowed motion
// being filmed, plays to its end instead of jumping there.
constexpr int kWatchdogSlackMs = 250;

bool& offscreenForTestFlag() {
    static bool animate = false;
    return animate;
}

bool& enabledFlag() {
    static bool enabled = true;
    return enabled;
}

std::vector<juce::Component*>& liveGhosts() {
    static std::vector<juce::Component*> ghosts;
    return ghosts;
}

int roundToInt(float v) { return (int)std::lround(v); }

class Impl;

// Attached window -> its engine, so dismiss() can find it.
std::unordered_map<const juce::Component*, Impl*>& registry() {
    static std::unordered_map<const juce::Component*, Impl*> map;
    return map;
}

// ----------------------------------------------------------------------------------------------
// Ghost: JUCE hides (or deletes) a popup window the instant it is dismissed, so the leaving
// animation runs on a picture of it in a click-through window of its own.
// ----------------------------------------------------------------------------------------------
class Ghost final
    : public juce::Component
    , private juce::Timer {
public:
    // `look` carries only plain numbers of the window's style (never its callbacks: the window is gone by now);
    // `pivot` is the screen point a scaled leave shrinks into.
    Ghost(juce::Image picture, juce::Rectangle<int> screenBounds, int styleFlags, juce::Point<int> dir,
          float startAlpha, bool reduceMotion, popup_motion::Style look = {}, juce::Point<float> pivot = {})
        : picture_(std::move(picture))
        , restBounds_(screenBounds)
        , restPos_(screenBounds.getPosition())
        , look_(std::move(look))
        , pivot_(pivot)
        , dir_(dir)
        , startAlpha_(startAlpha)
        , reduce_(reduceMotion)
        , updater_(this) {
        setOpaque(false);
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
        liveGhosts().push_back(this);
        setBounds(screenBounds);
        // Above every normal window: when a menu closes, juce brings the app window to the front, which would
        // bury a picture at the normal window level before it had faded.
        setAlwaysOnTop(true);
        addToDesktop(juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresKeyPresses |
                     juce::ComponentPeer::windowIgnoresMouseClicks |
                     (styleFlags & juce::ComponentPeer::windowHasDropShadow));
        setAlpha(startAlpha_);
        setVisible(true);

        driver_.start(
            updater_, popup_motion::durationMs(Phase::Out, reduce_, look_),
            [](float t) { return popup_motion::ease(Phase::Out, t); },
            [this](float e) {
                applyFrame(e);
                armWatchdog();
            },
            [this] { finish(); });
        armWatchdog();
    }

    ~Ghost() override { std::erase(liveGhosts(), this); }

    void stepForTest(double ms) { driver_.stepForTest(ms); }

    void paint(juce::Graphics& g) override {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(picture_, getLocalBounds().toFloat());
    }

private:
    void armWatchdog() {
        if (!finished_)
            startTimer((int)popup_motion::durationMs(Phase::Out, reduce_, look_) + kWatchdogSlackMs);
    }

    void applyFrame(float eased) {
        const auto f = popup_motion::frameAt(Phase::Out, eased, dir_, reduce_, look_);
        setAlpha(startAlpha_ * f.alpha);
        const auto offset = juce::Point<int>(roundToInt(f.offset.x), roundToInt(f.offset.y));
        if (std::abs(f.scale - 1.0f) < 1.0e-4f) {
            setTopLeftPosition(restPos_ + offset);
            return;
        }
        // A scaled leave (a popover that grows out of its opener): the picture shrinks into the pivot.
        const auto scaled =
            restBounds_.toFloat().transformedBy(juce::AffineTransform::scale(f.scale, f.scale, pivot_.x, pivot_.y));
        setBounds(scaled.toNearestInt().translated(offset.x, offset.y));
    }

    void finish() {
        if (finished_)
            return;
        finished_ = true;
        stopTimer();
        setVisible(false);
        // Never delete from inside the animator's own callback.
        juce::MessageManager::callAsync(
            [safe = juce::Component::SafePointer<Component>(this)] { delete safe.getComponent(); });
    }

    void timerCallback() override { finish(); }

    juce::Image picture_;
    juce::Rectangle<int> restBounds_;
    juce::Point<int> restPos_;
    popup_motion::Style look_;
    juce::Point<float> pivot_;
    juce::Point<int> dir_;
    float startAlpha_;
    bool reduce_;
    bool finished_ = false;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
};

// ----------------------------------------------------------------------------------------------
// Impl: one per attached window; deletes itself with the window.
// ----------------------------------------------------------------------------------------------
class Impl final
    : public juce::ComponentListener
    , private juce::Timer {
public:
    void setStyle(popup_motion::Style style) { style_ = std::move(style); }

    Impl(juce::Component& window, popup_motion::Style style, bool isMenu)
        : window_(&window)
        , isMenu_(isMenu)
        , style_(std::move(style))
        , updater_(&window)
        , snapshotTask_(*this) {
        registry()[&window] = this;
        window.addComponentListener(this);
        if (window.isVisible())
            startIn();
    }

    ~Impl() override {
        snapshotTask_.cancelPendingUpdate();
        if (window_ != nullptr)
            window_->removeComponentListener(this);
        if (repaintWatch_ != nullptr)
            repaintWatch_->owner = nullptr;
    }

    void componentVisibilityChanged(juce::Component&) override {
        if (window_->isVisible())
            startIn();
        else
            onHidden();
    }

    bool isDismissing() const { return leaving_; }

    void stepForTest(double ms) { driver_.stepForTest(ms); }

    // The live window fades out, then `reallyClose` runs (see PopupMotion::dismiss).
    void dismiss(std::function<void()> reallyClose) {
        if (leaving_)
            return;
        const bool offscreenOk = offscreenForTestFlag();
        if (!PopupMotion::isEnabled() || animationsOff() || !window_->isVisible() ||
            (!window_->isOnDesktop() && !offscreenOk)) {
            reallyClose();
            return;
        }
        const float startAlpha = animating_ ? window_->getAlpha() : 1.0f;
        const float startScale = animating_ ? lastScale_ : 1.0f;
        if (animating_) {
            driver_.stop(updater_);
            stopTimer();
        } else {
            restPos_ = window_->getPosition();
        }
        animating_ = false;
        leaving_ = true;
        ghosted_ = true; // the live window is what fades: no leaving picture on top of it
        pendingClose_ = std::move(reallyClose);
        reduce_ = prefersReducedMotion();
        dir_ = popup_motion::slideDirection(window_->getScreenBounds(), anchorPoint());
        window_->setInterceptsMouseClicks(false, false);
        disablePlatformAnimation(*window_);
        raiseForFade();

        driver_.start(
            updater_, popup_motion::durationMs(Phase::Out, reduce_, style_),
            [](float t) { return popup_motion::ease(Phase::Out, t); },
            [this, startAlpha, startScale](float e) {
                if (!leaving_)
                    return;
                const auto f = popup_motion::frameAt(Phase::Out, e, dir_, reduce_, style_);
                window_->setAlpha(startAlpha * f.alpha);
                applyBodyScale(startScale * f.scale);
                window_->setTopLeftPosition(restPos_ +
                                            juce::Point<int>(roundToInt(f.offset.x), roundToInt(f.offset.y)));
                armWatchdog(Phase::Out);
            },
            [this] { finishOut(); });
        armWatchdog(Phase::Out);
    }

    /** Whether the live window is above `other` on screen right now (always-on-top counts on every platform). */
    bool isAboveForTest(const juce::Component& other) const {
#if JUCE_MAC
        if (window_->getPeer() != nullptr && other.getPeer() != nullptr)
            return nativeWindowIsAbove(window_->getPeer()->getNativeHandle(), other.getPeer()->getNativeHandle());
#endif
        return window_->isAlwaysOnTop() && !other.isAlwaysOnTop();
    }

    void componentBeingDeleted(juce::Component&) override {
        // Dismissed menus, alerts and dialogs are usually deleted while still flagged visible, with
        // nothing left to draw: the picture taken while they were open is all there is.
        if (window_->isVisible() && !ghosted_ && PopupMotion::isEnabled() && !animationsOff())
            startOut(/*fresh=*/false);
        registry().erase(window_);
        // Unregistered here, not in the destructor: once window_ is cleared the destructor cannot, and a listener left
        // on the dying window is called again if anything changes its children before it is gone.
        window_->removeComponentListener(this);
        window_ = nullptr;
        delete this;
    }

private:
    struct SnapshotTask final : juce::AsyncUpdater {
        explicit SnapshotTask(Impl& o)
            : owner(o) {}
        void handleAsyncUpdate() override {
            owner.capture();
            owner.hideBeforeAChoiceDeletes();
        }
        Impl& owner;
    };

    // Sits where a component's cached image would and only listens: every repaint of the window or its rows retakes the
    // leaving picture. The window owns it, so it can outlive its Impl.
    struct RepaintWatch final : juce::CachedComponentImage {
        RepaintWatch(Impl& o, juce::Component& w)
            : owner(&o)
            , window(w) {}
        void paint(juce::Graphics& g) override { window.paintEntireComponent(g, false); }
        bool invalidateAll() override { return repainted(); }
        bool invalidate(const juce::Rectangle<int>&) override { return repainted(); }
        void releaseResources() override {}
        bool repainted() {
            if (owner != nullptr)
                owner->snapshotTask_.triggerAsyncUpdate();
            return true; // the repaint goes on as usual
        }
        Impl* owner;
        juce::Component& window;
    };

    // Choosing a row ends the menu's modal state and leaves the window visible; JUCE's own modal callback then deletes
    // it, and the chosen action runs before a picture opened after the deletion could show: the menu vanished, came
    // back and only then faded. The callback attached last runs first, so this one hides the window while it is whole,
    // and it leaves as it does on Escape. Attached a turn after the menu shows, once it is modal.
    void hideBeforeAChoiceDeletes() {
        if (!isMenu_ || std::exchange(choiceWatched_, true))
            return;
        juce::ModalComponentManager::getInstance()->attachCallback(
            window_,
            juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<juce::Component>(window_)](int) {
                if (auto* window = safe.getComponent())
                    window->setVisible(false);
            }));
    }

    // A menu that opens while another is up is that one's submenu.
    bool isSubmenu() const {
        return isMenu_ && std::any_of(registry().begin(), registry().end(), [this](const auto& entry) {
                   return entry.second != this && entry.second->isMenu_ && entry.first->isVisible();
               });
    }

    // The scale of the style's body about its pivot. Buffered while scaled: the panel's shadow is a blur, too dear to
    // redraw on every frame of the tween.
    void applyBodyScale(float scale) {
        auto* body = style_.body ? style_.body() : nullptr;
        if (body == nullptr)
            return;
        lastScale_ = scale;
        const bool scaled = std::abs(scale - 1.0f) > 1.0e-4f;
        if (scaled) {
            const auto pivot = style_.bodyPivot ? style_.bodyPivot() : juce::Point<float>();
            body->setTransform(juce::AffineTransform::scale(scale, scale, pivot.x, pivot.y));
        } else if (body->isTransformed()) {
            body->setTransform(juce::AffineTransform());
        }
        const bool buffered = body->getCachedComponentImage() != nullptr;
        if (buffered != scaled)
            body->setBufferedToImage(scaled);
    }

    // A press outside the window raises the app window it landed in (the press that closes a popup is also the one
    // that brings the app window forward), which at the normal window level buries the fading popup at once: it
    // seemed to pop out instead of shrinking. The fade runs above every normal window, as the leaving picture does.
    void raiseForFade() {
        if (window_->isAlwaysOnTop())
            return;
        window_->setAlwaysOnTop(true);
        raisedForFade_ = true;
    }

    void lowerAfterFade() {
        if (!raisedForFade_)
            return;
        raisedForFade_ = false;
        window_->setAlwaysOnTop(false);
    }

    juce::Point<int> anchorPoint() const { return style_.anchor ? style_.anchor() : synth::ui::pointerPosition(); }

    bool canAnimate() const { return PopupMotion::isEnabled() && !animationsOff() && window_->isOnDesktop(); }

    bool hasNativeTitleBar() const {
        auto* peer = window_->getPeer();
        return peer != nullptr && (peer->getStyleFlags() & juce::ComponentPeer::windowHasTitleBar) != 0;
    }

    void applyFrame(Phase phase, float eased, float time) {
        const auto f = popup_motion::frameAt(phase, eased, dir_, reduce_, style_, time);
        window_->setAlpha(f.alpha);
        applyBodyScale(f.scale);
        window_->setTopLeftPosition(restPos_ + juce::Point<int>(roundToInt(f.offset.x), roundToInt(f.offset.y)));
    }

    void startIn() {
        if (!canAnimate())
            return;
        if (animating_) {
            driver_.stop(updater_);
            stopTimer();
        } else {
            restPos_ = window_->getPosition();
        }
        reduce_ = prefersReducedMotion();
        dir_ = popup_motion::slideDirection(window_->getScreenBounds(), anchorPoint());
        disablePlatformAnimation(*window_);
        keepAboveWindowBehind(*window_);
        ghosted_ = false;
        cache_ = {};
        animating_ = true;

        applyFrame(Phase::In, 0.0f, 0.0f); // frame 0 before the first VBlank can show the window whole
        // The driver runs linear: the frame needs both the time (a fade that ends early) and the eased progress.
        driver_.start(
            updater_, popup_motion::durationMs(Phase::In, reduce_, style_), [](float t) { return t; },
            [this](float t) {
                if (!animating_)
                    return;
                applyFrame(Phase::In, popup_motion::ease(Phase::In, t, style_), t);
                armWatchdog(Phase::In);
            },
            [this] { finishIn(); });
        // If no VBlank ever arrives the window must not stay invisible.
        armWatchdog(Phase::In);

        if (!hasNativeTitleBar())
            snapshotTask_.triggerAsyncUpdate(); // a picture to leave with, even if dismissed at once

        // JUCE deletes a submenu with no warning, so its picture must always be current (the lit row).
        if (repaintWatch_ == nullptr && isSubmenu()) {
            repaintWatch_ = new RepaintWatch(*this, *window_);
            window_->setCachedComponentImage(repaintWatch_); // takes ownership
        }
    }

    void armWatchdog(Phase phase) {
        if (!closeScheduled_)
            startTimer((int)popup_motion::durationMs(phase, reduce_, style_) + kWatchdogSlackMs);
    }

    void finishIn() {
        stopTimer();
        if (!animating_)
            return;
        animating_ = false;
        window_->setAlpha(1.0f);
        window_->setTopLeftPosition(restPos_);
        applyBodyScale(1.0f);
        if (cache_.isNull())
            capture();
    }

    void timerCallback() override {
        if (leaving_)
            finishOut();
        else
            finishIn();
    }

    // The leaving tween is over: close for real one turn later (never from inside the animator's
    // own callback), then put back whatever the fade changed in case the window lives on.
    void finishOut() {
        if (!leaving_ || closeScheduled_)
            return;
        closeScheduled_ = true;
        stopTimer();
        window_->setAlpha(0.0f);
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<juce::Component>(window_)] {
            auto* window = safe.getComponent();
            if (window == nullptr)
                return;
            const auto it = registry().find(window);
            if (it != registry().end())
                it->second->runPendingClose();
        });
    }

    void runPendingClose() {
        auto close = std::move(pendingClose_);
        pendingClose_ = nullptr;
        juce::Component::SafePointer<juce::Component> safe(window_);
        if (close)
            close();
        if (safe == nullptr)
            return; // closed and gone
        // A close can itself be asynchronous (a call-out's dismiss() posts its hide), so the window may
        // still be up now: it stays faded out until a turn later shows whether it really went.
        juce::MessageManager::callAsync([safe] {
            auto* window = safe.getComponent();
            if (window == nullptr)
                return;
            if (const auto it = registry().find(window); it != registry().end())
                it->second->settleAfterClose();
        });
    }

    // After a close: put back what the fade changed, so a window that lives on (closing was vetoed, or it was
    // only hidden and is shown again) is whole.
    void settleAfterClose() {
        leaving_ = false;
        closeScheduled_ = false;
        lowerAfterFade();
        driver_.stop(updater_);
        window_->setInterceptsMouseClicks(true, true);
        window_->setAlpha(1.0f);
        window_->setTopLeftPosition(restPos_);
        applyBodyScale(1.0f);
    }

    void onHidden() {
        if (!canAnimate()) {
            animating_ = false;
            return;
        }
        startOut(/*fresh=*/true);
    }

    // The window's bounds at its resting place, whatever slide frame it is on right now.
    juce::Rectangle<int> restScreenBounds() const {
        return window_->getScreenBounds().translated(restPos_.x - window_->getX(), restPos_.y - window_->getY());
    }

    // Takes the picture the leaving ghost shows.
    void capture() {
        if (window_ != nullptr && window_->isVisible() && window_->isOnDesktop())
            takePicture();
    }

    void takePicture() {
        const auto bounds = restScreenBounds();
#if JUCE_MAC
        if (hasNativeTitleBar()) {
            int topInset = 0;
            auto image = captureNativeWindowImage(window_->getPeer()->getNativeHandle(), topInset);
            if (image.isValid()) {
                cache_ = std::move(image);
                cacheBounds_ = bounds.withTrimmedTop(-topInset);
            }
            return;
        }
#endif
        if (hasNativeTitleBar())
            return; // no way to picture the title bar on this platform: leave without a ghost
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(bounds);
        const float scale = display != nullptr ? (float)display->scale : 1.0f;
        cache_ = window_->createComponentSnapshot(window_->getLocalBounds(), true, scale);
        cacheBounds_ = bounds;
        cachePivot_ = scaledLeavePivot(bounds);
    }

    // The screen point a scaled leave (Style::outEndScale) shrinks into: the style's pivot, which is in the body's
    // parent space, moved to the screen while the window is still up.
    juce::Point<float> scaledLeavePivot(juce::Rectangle<int> screenBounds) const {
        if (!style_.bodyPivot)
            return screenBounds.getCentre().toFloat();
        const auto local = style_.bodyPivot();
        return {(float)screenBounds.getX() + local.x, (float)screenBounds.getY() + local.y};
    }

    // What the leaving picture needs of the style: plain numbers only, as the window is gone when it plays. Only a
    // style that scales its body changes the picture's leave; every other window keeps the shared one.
    popup_motion::Style leavingLook() const {
        popup_motion::Style look;
        if (style_.outEndScale < 1.0f) {
            look.outEndScale = style_.outEndScale;
            look.outSlidePx = style_.outSlidePx;
            look.outMs = style_.outMs;
        }
        return look;
    }

    // `fresh`: the window was just hidden and is still intact. Otherwise it is being deleted and
    // must not be touched, only pictured from what was cached while it was open.
    void startOut(bool fresh) {
        if (!PopupMotion::isEnabled() || animationsOff() || ghosted_)
            return;
        const float startAlpha = animating_ ? window_->getAlpha() : 1.0f;
        const auto slideOffset = window_->getPosition() - restPos_;
        if (animating_) {
            driver_.stop(updater_);
            animating_ = false;
            stopTimer();
        }
        if (fresh) {
            window_->setAlpha(1.0f);
            window_->setTopLeftPosition(restPos_);
            // A native-title window can only be pictured while it is shown, so it leaves with the
            // picture taken then; a plain one is pictured again now, as it is.
            if (window_->isOnDesktop() && (cache_.isNull() || !hasNativeTitleBar()))
                takePicture();
        }
        if (cache_.isNull())
            return;
        ghosted_ = true;
        const int flags = window_->getPeer() != nullptr ? window_->getPeer()->getStyleFlags() : 0;
        const auto bounds = cacheBounds_.translated(slideOffset.x, slideOffset.y);
        if (fresh) {
            new Ghost(cache_, bounds, flags, dir_, startAlpha, prefersReducedMotion(), leavingLook(),
                      cachePivot_); // self-deleting
            return;
        }
        // The window is inside ~Component: its native window is still up while its own members are gone. Opening
        // another native window now makes the OS send activation and z-order messages to that half-destroyed peer
        // (a Windows-only access violation), so the ghost opens one turn later, once the window is fully deleted.
        // macOS sends no such messages, so a submenu, which can only leave this way, is replaced there with no gap.
#if JUCE_MAC
        if (repaintWatch_ != nullptr) {
            new Ghost(cache_, bounds, flags, dir_, startAlpha, prefersReducedMotion(), leavingLook(),
                      cachePivot_); // self-deleting
            return;
        }
#endif
        juce::MessageManager::callAsync([picture = cache_, bounds, flags, dir = dir_, startAlpha,
                                         reduce = prefersReducedMotion(), look = leavingLook(), pivot = cachePivot_] {
            new Ghost(picture, bounds, flags, dir, startAlpha, reduce, look, pivot); // self-deleting
        });
    }

    juce::Component* window_;
    const bool isMenu_;
    bool choiceWatched_ = false;
    RepaintWatch* repaintWatch_ = nullptr; // a submenu's; owned by the window
    popup_motion::Style style_;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
    SnapshotTask snapshotTask_;
    juce::Point<int> dir_{0, 1};
    juce::Point<int> restPos_;
    float lastScale_ = 1.0f;
    bool reduce_ = false;
    bool animating_ = false;
    bool ghosted_ = false;
    bool leaving_ = false;
    bool closeScheduled_ = false;
    bool raisedForFade_ = false; // the fade made the window always-on-top: put back when it lives on
    std::function<void()> pendingClose_;
    juce::Image cache_;
    juce::Rectangle<int> cacheBounds_;
    juce::Point<float> cachePivot_;
};

} // namespace

static void attachOnce(juce::Component& window, popup_motion::Style style, bool isMenu) {
    if (window.getProperties().contains(kAttachedProperty))
        return;
    window.getProperties().set(kAttachedProperty, true);
    if (auto* alert = dynamic_cast<juce::AlertWindow*>(&window))
        installAlertKeys(*alert);               // every alert passes here once, with its buttons in
    new Impl(window, std::move(style), isMenu); // owns itself: deleted by componentBeingDeleted
}

void PopupMotion::attach(juce::Component& window, popup_motion::Style style) {
    attachOnce(window, std::move(style), false);
}

void PopupMotion::attachMenu(juce::Component& menuWindow) { attachOnce(menuWindow, {}, true); }

void PopupMotion::setStyle(juce::Component& window, popup_motion::Style style) {
    if (const auto it = registry().find(&window); it != registry().end())
        it->second->setStyle(std::move(style));
    else
        attach(window, std::move(style));
}

void PopupMotion::setEnabled(bool enabled) { enabledFlag() = enabled; }

bool PopupMotion::isEnabled() { return enabledFlag(); }

int PopupMotion::getNumLeavingGhosts() { return (int)liveGhosts().size(); }

std::vector<juce::Component*> PopupMotion::getLeavingGhostsForTest() { return liveGhosts(); }

void PopupMotion::stepLeavingGhostsForTest(double ms) {
    for (auto* ghost : liveGhosts())
        static_cast<Ghost*>(ghost)->stepForTest(ms);
}

bool PopupMotion::isPlatformAnimationOffForTest([[maybe_unused]] juce::Component& window) {
#if JUCE_MAC
    auto* peer = window.getPeer();
    return peer != nullptr && nativeWindowAnimationIsOff(peer->getNativeHandle());
#else
    return true;
#endif
}

void PopupMotion::setAnimateOffScreenForTest(bool animate) { offscreenForTestFlag() = animate; }
bool PopupMotion::animatesOffScreenForTest() { return offscreenForTestFlag(); }

void PopupMotion::stepMotionForTest(juce::Component& window, double ms) {
    if (const auto it = registry().find(&window); it != registry().end())
        it->second->stepForTest(ms);
}

bool PopupMotion::isAboveForTest(const juce::Component& window, const juce::Component& other) {
    const auto it = registry().find(&window);
    return it != registry().end() && it->second->isAboveForTest(other);
}

void PopupMotion::dismiss(juce::Component& window, std::function<void()> reallyClose) {
    const auto it = registry().find(&window);
    if (it == registry().end()) {
        reallyClose();
        return;
    }
    it->second->dismiss(std::move(reallyClose));
}

void PopupMotion::dismissModal(juce::Component& window) {
    dismiss(window, [safe = juce::Component::SafePointer<juce::Component>(&window)] {
        if (auto* w = safe.getComponent())
            w->exitModalState(0);
    });
}

void PopupMotion::tellContentItLeaves(juce::CallOutBox& box) {
    for (auto* child : box.getChildren())
        if (auto* content = dynamic_cast<PopoverContent*>(child))
            content->onPopoverLeaving();
}

void PopupMotion::dismissCallOut(juce::CallOutBox& box) {
    tellContentItLeaves(box);
    dismiss(box, [safe = juce::Component::SafePointer<juce::CallOutBox>(&box)] {
        if (auto* b = safe.getComponent())
            b->dismiss();
    });
}

bool PopupMotion::isDismissing(const juce::Component& window) {
    const auto it = registry().find(&window);
    return it != registry().end() && it->second->isDismissing();
}

// JUCE's modal manager owns a dialog launched asynchronously and deletes it only from DeletedAtShutdown, after the
// application object and the main window are gone. A dialog destructor that touches either (the Settings window writes
// the app properties and unregisters from the theme manager) then crashes on quit. Deleting here is safe: the
// manager watches componentBeingDeleted, drops its own delete and cancels the modal item.
void deleteOpenModalDialogs() {
    auto* manager = juce::ModalComponentManager::getInstance();
    if (manager == nullptr)
        return;
    std::vector<juce::Component::SafePointer<juce::DialogWindow>> dialogs;
    for (int i = 0; i < manager->getNumModalComponents(); ++i)
        if (auto* dialog = dynamic_cast<juce::DialogWindow*>(manager->getModalComponent(i)))
            dialogs.emplace_back(dialog);
    for (auto& dialog : dialogs)
        if (dialog != nullptr)
            delete dialog.getComponent();
    const auto nonModal = std::exchange(nonModalDialogs(), {});
    for (const auto& dialog : nonModal)
        if (dialog != nullptr)
            delete dialog.getComponent();
}

} // namespace synth::ui
