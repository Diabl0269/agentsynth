// PopupHost.cpp -- opens a popover (launchPopover, PopoverSlot) and relays the app's shortcuts out of it.
#include "PopupHost.h"
#include "TestMode/AutomationHiding.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/DialogTooltip.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Layout/OpenedFrom.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/PopoverPointer.h"
#include "UI/Layout/PressBeneath.h"
#include "UI/Theme/PopoverTheme.h"
#include <limits>
#include <map>
#include <optional>

namespace synth::ui {

namespace {

class CallOutShortcutRelay;
std::map<const juce::Component*, CallOutShortcutRelay*>& relays() {
    static std::map<const juce::Component*, CallOutShortcutRelay*> map;
    return map;
}

/** Owned by nobody: deletes itself when the box it listens to is deleted. */
class CallOutShortcutRelay
    : public juce::KeyListener
    , private juce::ComponentListener {
public:
    CallOutShortcutRelay(juce::CallOutBox& box, juce::Component* anchor, bool closeOnUndo)
        : relay_(makeAppShortcutRelay(
              anchor, [safeBox = juce::Component::SafePointer<juce::CallOutBox>(&box), closeOnUndo](bool afterwards) {
                  // The content of the box tells itself what an undo or redo may change under it.
                  if (safeBox != nullptr && safeBox->getNumChildComponents() > 0)
                      if (auto* aware = dynamic_cast<AppUndoAware*>(safeBox->getChildComponent(0))) {
                          if (afterwards)
                              aware->appUndoneOrRedone();
                          else
                              aware->appAboutToUndoOrRedo();
                      } else if (afterwards && closeOnUndo)
                          closeHostingWindow(*safeBox->getChildComponent(0));
              })) {
        box.addKeyListener(this);
        box.addComponentListener(this);
        relays()[&box] = this;
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override { return relay_ && relay_(key); }

private:
    void componentBeingDeleted(juce::Component& component) override {
        component.removeKeyListener(this);
        component.removeComponentListener(this);
        relays().erase(&component);
        delete this;
    }

    std::function<bool(const juce::KeyPress&)> relay_;
};

// The call-out every popover opens in. Escape and a press outside are decided here, once, for every content:
//   - Escape (from the box, or from a text field inside it) lets the content put things back, then fades the live
//     window out, and the keyboard goes back to the trigger. A second Escape while it fades does nothing.
//   - A press on the trigger or on the area the box points at closes it through the fade and is consumed: the box stays
//     modal while it fades, so the press never reaches the button and re-opens the popover.
//   - A press anywhere else closes it the way JUCE does, so that press still lands where it was aimed; the leaving
//     picture fades it. Click-away commits; only Escape cancels.
//   - The box's window is a rectangle around the bubble: the strip beside the arrow and the shadow margin are inside it
//     but outside what it draws. A press there is a press anywhere else: on its release the box closes the same way
//     and the click lands on what is under it (PressBeneath.h).
//   - It is its own native window, so the main window's tooltip window draws its tips under it: the box hosts a tooltip
//     window of its own (a child, deleted before the box), and every control in any popover gets its tip, a greyed
//     one's reason included.
class PopoverBox final
    : public juce::CallOutBox
    , private juce::FocusChangeListener {
public:
    PopoverBox(juce::Component& content, juce::Rectangle<int> area, PopoverOptions options)
        : juce::CallOutBox(content, area, nullptr)
        , content_(content)
        , lastContentBounds_(content.getBounds())
        , area_(area)
        , options_(std::move(options))
        , triggerToFocus_(options_.trigger != nullptr ? options_.trigger : options_.escapeFocus) {
        pickSide();
        // The look and feel has already attached the call-out with the shared style from its constructor.
        auto style = options_.style;
        if (growsFromOpener()) {
            style = popup_motion::growStyle();
            style.body = [this]() -> juce::Component* { return &content_; };
            style.bodyPivot = [this] { return growPivot(); };
        }
        if (!style.anchor)
            style.anchor = [area] { return area.getCentre(); };
        PopupMotion::setStyle(*this, std::move(style));
        tooltip_ = std::make_unique<AppTooltipWindow>(this, dialog_tooltip::appProperties());
        tooltip_->setComponentID("popoverTooltip"); // test mode reads and screenshots the tip by this id
        juce::Desktop::getInstance().addFocusChangeListener(this);
    }

    ~PopoverBox() override {
        tooltip_.reset(); // the tip and its fading ghost go while the box's own window is still whole
        juce::Desktop::getInstance().removeFocusChangeListener(this);
        for (auto& editor : labelEditors_)
            if (editor != nullptr)
                editor->removeKeyListener(&labelEscape_);
        // Escape puts the keyboard back where the user was: on the button that opened the popover. A grab made while
        // this window still holds the keys is lost with it, so it happens here.
        if (!returnFocusOnClose_)
            return;
        auto* target = options_.findEscapeFocus ? options_.findEscapeFocus() : triggerToFocus_.getComponent();
        if (target != nullptr && target->getWantsKeyboardFocus() && target->isShowing())
            target->grabKeyboardFocus();
    }

    void closeReturningFocus() {
        returnFocusOnClose_ = true;
        PopupMotion::dismissCallOut(*this);
    }

    bool keyPressed(const juce::KeyPress& key) override {
        if (key.isKeyCode(juce::KeyPress::escapeKey)) {
            escape();
            return true;
        }
        if (synth::ui::optionStepWithin(content_, key))
            return true;
        return juce::CallOutBox::keyPressed(key);
    }

    // The background, arrow and shadow are painted here, not by the content the motion scales: they follow its scale.
    void paint(juce::Graphics& g) override {
        g.addTransform(content_.getTransform());
        juce::CallOutBox::paint(g);
    }

    // The motion's scale reaches the box as a child change. JUCE would re-place the window around the scaled content
    // on every frame (and keep the size of the first, 40% frame); only a real change of the content's size or place
    // does that, measured from where the call-out first put it. The scaled bubble also covers more
    // than the content, so the whole box repaints.
    void childBoundsChanged(juce::Component* child) override {
        if (child == &content_ && content_.getBounds() == lastContentBounds_) {
            repaint();
            return;
        }
        lastContentBounds_ = content_.getBounds();
        // A resize can land while the grow motion still scales the content (a History list's rows arriving): JUCE
        // would size the window around the scaled content for good, so it places it with the scale off.
        const auto scale = content_.getTransform();
        content_.setTransform({});
        if (side_.has_value() && child == &content_)
            place();
        else
            juce::CallOutBox::childBoundsChanged(child);
        content_.setTransform(scale);
    }

    void inputAttemptWhenModal() override {
        if (pressStaysOrFades(pointerPosition()))
            return;
        closeForPressElsewhere();
    }

    // JUCE's call-out takes only the bubble, so a press in the rest of its window reached no component and did nothing:
    // the whole window is the box's, and mouseDown sorts the press by the bubble's own shape.
    bool hitTest(int, int) override { return true; }

    void mouseDown(const juce::MouseEvent& e) override {
        if (e.eventComponent != this || juce::CallOutBox::hitTest(e.x, e.y))
            return; // on the bubble (its border or arrow): part of the popover
        if (!pressStaysOrFades(e.getScreenPosition()))
            pressOutsideShape_.pressed(e);
    }

    void mouseUp(const juce::MouseEvent&) override {
        if (!pressOutsideShape_.released() || PopupMotion::isDismissing(*this) || !isCurrentlyModal(false))
            return;
        closeForPressElsewhere();
        pressOutsideShape_.land(*this);
    }

private:
    // A press outside the bubble that does not close it the JUCE way: it is part of the opening hold, the box is
    // already leaving (consumed), or it is on the trigger or the area the box points at (closes through the fade,
    // consumed).
    bool pressStaysOrFades(juce::Point<int> screen) {
        if (options_.holdGestureDown && options_.holdGestureDown())
            return true;
        if (PopupMotion::isDismissing(*this))
            return true;
        const bool onTrigger = options_.trigger != nullptr && options_.trigger->getScreenBounds().contains(screen);
        if (onTrigger || area_.contains(screen)) {
            PopupMotion::dismissCallOut(*this);
            return true;
        }
        return false;
    }

    // The way JUCE closes a call-out for a press on another window, so that press lands; the leaving picture fades it.
    void closeForPressElsewhere() {
        exitModalState(0);
        setVisible(false);
    }

    // JUCE picks the side that is nearest at each size, so a box that grows would jump from under its button to beside
    // it. Content that says how large it gets has its side picked once, and place() keeps the box there.
    void pickSide() {
        if (juce::Desktop::getInstance().getDisplays().getDisplayForRect(area_) == nullptr)
            return;
        if ((options_.preferAbove && takeRoomAbove()) || (options_.preferRight && takeRoomOn({1, 0})))
            return;
        const auto* content = dynamic_cast<const PopoverContent*>(&content_);
        const auto largest = content != nullptr ? content->largestSize() : juce::Point<int>();
        if (largest.isOrigin())
            return;
        int least = std::numeric_limits<int>::max();
        for (const juce::Point<int> side : {juce::Point<int>{0, 1}, {0, -1}, {1, 0}, {-1, 0}})
            if (const int missing = missingRoom(side, largest); missing < least) {
                least = missing;
                side_ = side;
            }
        place();
    }

    // Above the button when the content fits there, after it has had the chance to shorten itself.
    bool takeRoomAbove() {
        const juce::Point<int> above{0, -1};
        auto* content = dynamic_cast<PopoverContent*>(&content_);
        if (content != nullptr)
            content->fitRoomAbove(roomOn(above).getHeight() - 2 * getBorderSize());
        return takeRoomOn(above);
    }

    // On that side when the content fits there at its largest.
    bool takeRoomOn(juce::Point<int> side) {
        const auto* content = dynamic_cast<const PopoverContent*>(&content_);
        auto size = content != nullptr ? content->largestSize() : juce::Point<int>();
        if (size.isOrigin())
            size = {content_.getWidth(), content_.getHeight()};
        if (missingRoom(side, size) != 0)
            return false;
        side_ = side;
        place();
        return true;
    }

    // The part of the screen on `side` of the button, with the border the arrow takes up.
    juce::Rectangle<int> roomOn(juce::Point<int> side) const {
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(area_);
        const auto screen = display != nullptr ? display->userBounds.getLargestIntegerWithin() : area_;
        const int border = getBorderSize();
        if (side.y != 0)
            return side.y > 0 ? screen.withTop(area_.getBottom() - border) : screen.withBottom(area_.getY() + border);
        return side.x > 0 ? screen.withLeft(area_.getRight() - border) : screen.withRight(area_.getX() + border);
    }

    int missingRoom(juce::Point<int> side, juce::Point<int> size) const {
        const auto room = roomOn(side);
        const int missing = side.y != 0 ? size.y - room.getHeight() : size.x - room.getWidth();
        return juce::jmax(0, missing + 2 * getBorderSize());
    }

    // Where its side is too small for it, the box slides over the button by what is missing: never off the screen, and
    // without a jump while it grows.
    void place() {
        const auto over = -*side_ * missingRoom(*side_, {content_.getWidth(), content_.getHeight()});
        const auto room = roomOn(*side_);
        updatePosition(area_ + over, room.getUnion(room + over));
    }

    bool growsFromOpener() const {
        const auto* content = dynamic_cast<const PopoverContent*>(&content_);
        return content != nullptr && content->growsFromOpener();
    }

    // The middle of what the box points at, in the box's own space (the space the content's transform is in).
    juce::Point<float> growPivot() const {
        const auto local = getLocalPoint(nullptr, area_.getCentre());
        return getLocalBounds().getConstrainedPoint(local).toFloat();
    }

    void escape() {
        if (PopupMotion::isDismissing(*this))
            return;
        if (auto* cancellable = dynamic_cast<PopoverContent*>(&content_))
            cancellable->onPopoverCancel();
        returnFocusOnClose_ = true;
        PopupMotion::dismissCallOut(*this);
    }

    // A juce::TextEditor swallows Escape; sent up instead, it reaches this box. An editor with its own Escape stays.
    // A label's editor (a slider's value box) cannot bubble: the label deletes the editor on Escape before the editor's
    // own hook runs. A key listener sees the key first, so the box closes at the same moment the label cancels its
    // edit.
    void letEscapeReachBoxFrom(juce::Component& root) {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(&root); editor != nullptr && !editor->onEscapeKey) {
            if (dynamic_cast<juce::Label*>(editor->getParentComponent()) != nullptr) {
                editor->addKeyListener(&labelEscape_);
                labelEditors_.add(editor);
            } else {
                bubbleEscapeToParents(*editor);
            }
        }
        for (auto* child : root.getChildren())
            letEscapeReachBoxFrom(*child);
    }

    void visibilityChanged() override {
        if (isVisible())
            letEscapeReachBoxFrom(content_);
        else
            PopupMotion::tellContentItLeaves(*this); // a press elsewhere hides the box with no fade of its own
    }

    // Editors made later (a label's editor) take focus when they appear.
    void globalFocusChanged(juce::Component* focused) override {
        if (focused != nullptr && isParentOf(focused))
            letEscapeReachBoxFrom(*focused);
    }

    struct LabelEscape final : juce::KeyListener {
        explicit LabelEscape(PopoverBox& boxToClose)
            : box(boxToClose) {}
        bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
            if (key.isKeyCode(juce::KeyPress::escapeKey))
                box.escape();
            return false; // the label still cancels its own edit
        }
        PopoverBox& box;
    };

    juce::Component& content_;
    std::unique_ptr<AppTooltipWindow> tooltip_;
    juce::Rectangle<int> lastContentBounds_;
    juce::Rectangle<int> area_;
    std::optional<juce::Point<int>> side_; ///< which way from the button the box lies, when it is kept to one side
    PopoverOptions options_;
    LabelEscape labelEscape_{*this};
    juce::Array<juce::Component::SafePointer<juce::TextEditor>> labelEditors_;
    juce::Component::SafePointer<juce::Component> triggerToFocus_;
    bool returnFocusOnClose_ = false;
    PressOutsideShape pressOutsideShape_;
};

// Owns the content and the box; JUCE's modal manager deletes this callback (and with it both) once the box leaves
// modal state. Mirrors juce::CallOutBox::launchAsynchronously, which keeps its own copy private.
class PopoverLaunch final
    : public juce::ModalComponentManager::Callback
    , private juce::Timer {
public:
    PopoverLaunch(std::unique_ptr<juce::Component> content, juce::Rectangle<int> area, PopoverOptions options)
        : content_(std::move(content))
        , box_(*content_, area, std::move(options)) {
        box_.setVisible(true);
        box_.enterModalState(true, this);
        startTimer(200);
    }

    void modalStateFinished(int) override {}

    // A popover must not outlive the app being in front; it leaves through the same fade as every other close.
    void timerCallback() override {
        const auto* content = dynamic_cast<const PopoverContent*>(content_.get());
        if (!synth::testmode::appIsInFront() && (content == nullptr || !content->staysWhileAppIsBehind()))
            PopupMotion::dismissCallOut(box_);
    }

    PopoverBox& box() { return box_; }

private:
    std::unique_ptr<juce::Component> content_;
    PopoverBox box_;
};

} // namespace

void relayAppShortcutsFromCallOut(juce::CallOutBox& box, juce::Component* anchor, bool closeOnUndo) {
    new CallOutShortcutRelay(box, anchor, closeOnUndo);
}

juce::Point<int> popoverPointerPosition() { return pointerPosition(); }

namespace test_hooks {
bool offerKeyToPopoverForTest(juce::CallOutBox& box, const juce::KeyPress& key) {
    const auto it = relays().find(&box);
    return it != relays().end() && it->second->keyPressed(key, &box);
}

PopoverLauncher& popoverLauncherForTest() {
    static PopoverLauncher launcher;
    return launcher;
}
} // namespace test_hooks

juce::CallOutBox* launchPopover(std::unique_ptr<juce::Component> content, juce::Rectangle<int> area,
                                juce::Component* anchor, PopoverOptions options) {
    jassert(content != nullptr);
    setOpenedFrom(*content, anchor);
    // Its colours were read in its constructor, before it was in a popover: it reads them again.
    synth::theme::markPopoverSurface(*content);
    content->sendLookAndFeelChange();
    juce::CallOutBox* box = nullptr;
    const bool closeOnUndo = options.closeOnUndo;
    if (auto& launcher = test_hooks::popoverLauncherForTest())
        box = launcher(std::move(content), area);
    else if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
        return nullptr; // a CallOutBox places itself on a display and crashes without one (a headless test run)
    else
        box = &(new PopoverLaunch(std::move(content), popupAnchorArea(area), std::move(options)))->box();
    if (box != nullptr && anchor != nullptr)
        relayAppShortcutsFromCallOut(*box, anchor, closeOnUndo);
    return box;
}

PopoverSlot::Result PopoverSlot::open(const std::function<std::unique_ptr<juce::Component>()>& makeContent,
                                      juce::Rectangle<int> area, juce::Component* anchor, PopoverOptions options) {
    if (isOpen()) {
        if (box_ != nullptr && PopupMotion::isDismissing(*box_))
            return Result::Ignored;
        close();
        return Result::ClosedIt;
    }
    auto content = makeContent();
    if (content == nullptr)
        return Result::Ignored;
    const bool contentKeptByTest = static_cast<bool>(test_hooks::popoverLauncherForTest());
    content_ = content.get();
    box_ = launchPopover(std::move(content), area, anchor, std::move(options));
    if (box_ == nullptr && !contentKeptByTest) {
        content_ = nullptr; // nothing opened, and the content is gone with the launch
        return Result::Ignored;
    }
    return Result::Opened;
}

bool PopoverSlot::isOpen() const {
    if (box_ != nullptr)
        return box_->isVisible();
    return content_ != nullptr; // a test launcher that kept the content and made no box
}

void PopoverSlot::close() {
    if (box_ != nullptr)
        PopupMotion::dismissCallOut(*box_);
    else if (content_ != nullptr)
        closeHostingWindow(*content_);
}

void PopoverSlot::closeReturningFocus() {
    if (auto* box = dynamic_cast<PopoverBox*>(box_.getComponent()))
        box->closeReturningFocus();
    else
        close();
}

} // namespace synth::ui
