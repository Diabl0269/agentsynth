// AllEqsHost.cpp -- opening, switching and following the graph.
#include "AllEqsHost.h"
#include "AllEqsTrackList.h"
#include "AllEqsWindow.h"
#include "AudioEngine/AudioEngine.h"
#include "MainWindowPlacement.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/OpenedFrom.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/ModuleViews/EQScan/EqClashPlacesMenu.h"
#include "UI/ModuleViews/EQSuggest/EQSuggestControls.h"
#include "UI/ModuleViews/EQWindow.h"

namespace synth::ui {

namespace {
bool& createsNativeWindows() {
    static bool native = true;
    return native;
}

bool isEq(const juce::AudioProcessorGraph::Node& node) {
    return dynamic_cast<const ParametricEQModule*>(node.getProcessor()) != nullptr;
}

juce::String uuidOf(const juce::AudioProcessorGraph::Node& node) { return node.properties["uuid"].toString(); }

/** It never slides: it saves its place when it closes, and a slide would be saved with it. From a button its content
 *  grows out of that button; the window itself stays put. */
popup_motion::Style motionFrom(juce::DialogWindow& dialog, juce::Component* opener) {
    popup_motion::Style style;
    if (opener != nullptr) {
        style = popup_motion::growStyle();
        const juce::Component::SafePointer<juce::DialogWindow> window(&dialog);
        const juce::Component::SafePointer<juce::Component> from(opener);
        style.anchor = [window, from] {
            auto* at = from != nullptr ? from.getComponent() : static_cast<juce::Component*>(window.getComponent());
            return at != nullptr ? at->getScreenBounds().getCentre() : juce::Point<int>();
        };
        style.body = [window]() -> juce::Component* {
            return window != nullptr ? window->getContentComponent() : nullptr;
        };
        // The window's point nearest the button, so the content never starts outside the window.
        style.bodyPivot = [window, anchor = style.anchor] {
            return window != nullptr ? window->getLocalBounds()
                                           .getConstrainedPoint(window->getLocalPoint(nullptr, anchor()))
                                           .toFloat()
                                     : juce::Point<float>();
        };
    }
    style.inSlidePx = 0.0f;
    style.outSlidePx = 0.0f;
    return style;
}
} // namespace

void AllEqsHost::setCreatesNativeWindowsForTest(bool native) { createsNativeWindows() = native; }

AllEqsHost::AllEqsHost(GraphEditor& editor, CanvasCardKeyboard& keys, AppUndoManager* undo)
    : editor_(editor)
    , keys_(keys)
    , undo_(undo) {}

AllEqsHost::~AllEqsHost() { close(); }

void AllEqsHost::setApp(juce::Component* mainWindow, juce::ApplicationProperties* settings) {
    mainWindow_ = mainWindow;
    settings_ = settings;
}

AllEqsWindow* AllEqsHost::getWindow() const {
    return window_ != nullptr && !window_->isClosing() ? window_.getComponent() : nullptr;
}

EQWindow* AllEqsHost::getBody() const {
    auto* window = getWindow();
    return window != nullptr ? window->getShell().getBody() : nullptr;
}

juce::String AllEqsHost::getEditedEq() const {
    auto* window = getWindow();
    const auto* node = window != nullptr ? window->getShell().getNode() : nullptr;
    return node != nullptr ? uuidOf(*node) : juce::String();
}

AllEqsHost::Node* AllEqsHost::findEq(const juce::String& uuid) const {
    if (uuid.isNotEmpty())
        for (auto* node : editor_.getAudioEngine().getGraph().getNodes())
            if (isEq(*node) && uuidOf(*node) == uuid)
                return node;
    return nullptr;
}

// By the order the list still has from before the removal; a window with no EQ has none to go by.
AllEqsHost::Node* AllEqsHost::neighbourOf(const juce::String& uuid) {
    const auto exists = [this](const juce::String& eq) { return findEq(eq) != nullptr; };
    if (auto* next = findEq(window_->getShell().getList().getDirectory().neighbourOf(uuid, exists)))
        return next;
    return findEq(directory().neighbourOf(uuid, exists));
}

void AllEqsHost::showEq(const juce::String& eqUuid, std::optional<EqTicks> ticks) {
    auto* node = findEq(eqUuid);
    if (node == nullptr)
        return;
    userSwitch_ = false; // only editEq() sets it, for a switch made in the window
    if (getWindow() == nullptr)
        ticks_->clear(); // ticks belong to the window they were made in
    if (ticks.has_value()) {
        *ticks_ = std::move(*ticks);
        if (auto* body = getBody(); body != nullptr && body->getCompare() != nullptr)
            body->getCompare()->getModel().shareTicks(ticks_);
    }
    auto* window = getWindow();
    if (window == nullptr) {
        close(); // one still fading out
        open(node, nullptr);
        return;
    }
    if (getEditedEq() == eqUuid) {
        cancelPendingUpdate();
        window->toFront(true);
        if (!window->hasKeyboardFocus(true))
            EqBodyState().focusIn(*getBody());
        return;
    }
    pending_ = eqUuid;
    triggerAsyncUpdate();
}

void AllEqsHost::handleAsyncUpdate() {
    const bool userSwitch = std::exchange(userSwitch_, false);
    auto* window = getWindow();
    auto* node = findEq(pending_);
    if (window == nullptr || node == nullptr || getEditedEq() == pending_)
        return;
    gesture(false);         // a drag on the old curve is a step of its own
    auto* body = getBody(); // none while the window has no EQ to show
    const auto state = body != nullptr ? EqBodyState::of(*body).forAnotherEq() : EqBodyState();
    window->toFront(true);
    if (userSwitch)
        carryTicksAcross(getEditedEq(), pending_);
    // Keys on the list or the toolbar stay there: they outlive the body.
    const bool outsideBody =
        window->getShell().hasKeyboardFocus(true) && (body == nullptr || !body->hasKeyboardFocus(true));
    replaceBody(node, state);
    if (!outsideBody)
        state.focusIn(*getBody());
}

// A scan is started from the window and answers in it, so it does not go on without one.
void AllEqsHost::cancelScan() {
    if (auto* scan = keys_.getEqClashScan())
        scan->cancel();
}

void AllEqsHost::close() {
    if (window_ != nullptr)
        cancelScan();
    cancelPendingUpdate();
    userSwitch_ = false;
    closePlaces();
    followProject(false);
    delete window_.getComponent();
    gesture_.reset();
}

void AllEqsHost::beforeNodesRemoved(const std::vector<juce::AudioProcessorGraph::NodeID>& nodes) {
    if (window_ == nullptr)
        return;
    window_->getShell().getList().letGo();
    window_->getShell().getEditLine().letGo();
    const auto* edited = window_->getShell().getNode();
    if (edited != nullptr && std::find(nodes.begin(), nodes.end(), edited->nodeID) != nodes.end())
        beforeAnyNodeRemoved();
}

// A drag still held must not record a step that would swallow the removal now under way: letting go of its token ends
// it without one.
void AllEqsHost::beforeAnyNodeRemoved() {
    gesture_.reset();
    if (window_ != nullptr) {
        window_->getShell().getList().letGo();
        window_->getShell().getEditLine().letGo();
    }
}

void AllEqsHost::graphSettled() {
    auto* window = getWindow();
    if (window == nullptr)
        return;
    auto* body = getBody();
    const auto state = body != nullptr ? EqBodyState::of(*body) : EqBodyState();
    if (auto* node = findEq(lastEdited_)) {
        if (body != nullptr && node->getProcessor() == window->getShell().getNode()->getProcessor()) {
            linkToCard(*body, *node); // its card may be a new one
            refreshList();
        } else
            replaceBody(node, state);
        return;
    }
    if (auto* next = neighbourOf(lastEdited_); next != nullptr || body != nullptr)
        replaceBody(next, state.forAnotherEq());
    else
        refreshList();
}

void AllEqsHost::refreshTheme() {
    if (window_ == nullptr)
        return;
    window_->sendLookAndFeelChange();
    refreshList();
}

// The keyboard stays where it was: an undo made from the main window must not pull it over here.
void AllEqsHost::replaceBody(Node* node, const EqBodyState& state) {
    auto& shell = window_->getShell();
    const bool bodyFocus = state.focus != EqBodyState::Focus::none;
    auto& toolbar = shell.getToolbar();
    // These are disabled when no EQ is left, so the keys have to be somewhere else by then.
    const bool hadFocus = bodyFocus || toolbar.getSpectrumToggle().hasKeyboardFocus(true) ||
                          toolbar.getScanButton().hasKeyboardFocus(true) ||
                          toolbar.getSuggestControls().button.hasKeyboardFocus(true) ||
                          toolbar.getSuggestControls().bar.hasKeyboardFocus(true);
    shell.detachBody(); // the old one goes first: it ends its solo and lets go of its listeners
    gesture_.reset();
    if (node == nullptr) {
        shell.setBody(nullptr, nullptr);
        refreshList();
        if (hadFocus && shell.getListPane().isShown())
            shell.getList().focusRows();
        else if (hadFocus)
            shell.getToolbar().getListButton().grabKeyboardFocus();
        return;
    }
    lastEdited_ = uuidOf(*node);
    auto body = makeBody(*node);
    state.applyTo(*body);
    shell.setBody(std::move(body), node);
    refreshList();
    state.glideIn(*shell.getBody());
    if (bodyFocus)
        state.focusIn(*shell.getBody());
}

std::unique_ptr<EQWindow> AllEqsHost::makeBody(Node& node) {
    auto body = std::make_unique<EQWindow>(*dynamic_cast<ParametricEQModule*>(node.getProcessor()));
    juce::WeakReference<AllEqsHost> weak(this);
    const auto bracket = [weak](bool begins) {
        return [weak, begins] {
            if (weak != nullptr)
                weak->gesture(begins);
        };
    };
    body->setGestureCallbacks(bracket(true), bracket(false));
    body->onAppShortcut = [weak](const juce::KeyPress& key) { return weak != nullptr && weak->relayKey(key); };
    linkToCard(*body, node);
    body->setUndoManager(undo_);
    body->setShortcutManager(keys_.getShortcutManager());
    if (auto* source = keys_.getEqCompareSource())
        body->compareWith(*source, uuidOf(node), ticks_);
    return body;
}

void AllEqsHost::open(Node* node, juce::Component* opener) {
    if (auto& hook = test_hooks::eqWindowHookForTest()) {
        if (node != nullptr)
            hook(makeBody(*node));
        return;
    }
    // A host with no display (a headless runner) cannot open a native window: JUCE's X11 code ends the process there.
    if (createsNativeWindows() && !synth::hasMainDisplay())
        return;
    auto* owner = mainWindow_ != nullptr ? mainWindow_.getComponent() : &editor_;
    window_ = new AllEqsWindow(*this, settings_, *owner, createsNativeWindows());
    window_->onAppShortcut = [weak = juce::WeakReference<AllEqsHost>(this)](const juce::KeyPress& key) {
        return weak != nullptr && weak->relayKey(key);
    };
    window_->onClosing = [weak = juce::WeakReference<AllEqsHost>(this)] {
        if (weak != nullptr) {
            weak->closePlaces();
            weak->cancelScan();
        }
    };
    auto& shell = window_->getShell();
    shell.getToolbar().getScanButton().onClick = [this] { pressScan(); };
    shell.getList().onShowPlaces = [this](const juce::String& strip) { showPlaces(strip); };
    shell.onListMoved = [this] {
        if (window_ != nullptr && !window_->getShell().getListPane().isShown())
            closePlaces();
    };
    // The filter would type the bracket of a step key before the window ever saw it.
    window_->getShell().onFilterKey = [weak = juce::WeakReference<AllEqsHost>(this)](const juce::KeyPress& key) {
        return weak != nullptr && weak->stepKey(key);
    };
    lastEdited_ = node != nullptr ? uuidOf(*node) : juce::String();
    window_->getShell().setBody(node != nullptr ? makeBody(*node) : nullptr, node);
    followProject(true);
    refreshList();
    PopupMotion::launchNonModalDialog(
        *window_, owner, [from = juce::Component::SafePointer<juce::Component>(opener)](juce::DialogWindow& dialog) {
            return motionFrom(dialog, from.getComponent());
        });
    if (node == nullptr && window_->getShell().getListPane().isShown())
        window_->getShell().getList().focusRows();
}

// Names, colours and tracks change without a change of the graph, and a scan runs on its own.
void AllEqsHost::followProject(bool follow) {
    if (project_ != nullptr)
        project_->removeChangeListener(this);
    project_ = follow ? keys_.getEqCompareSource() : nullptr;
    if (project_ != nullptr)
        project_->addChangeListener(this);
    if (scan_ != nullptr)
        scan_->removeChangeListener(this);
    scan_ = follow ? keys_.getEqClashScan() : nullptr;
    if (scan_ != nullptr)
        scan_->addChangeListener(this);
    scanning_ = scanStale_ = scanStopped_ = false;
    scanRefusal_.clear();
}

// The menu of a control in the window names the EQ's card.
void AllEqsHost::linkToCard(EQWindow& body, const Node& node) const {
    for (auto* card : editor_.getModuleComponents())
        if (card != nullptr && card->getNodeId() == node.nodeID)
            setOpenedFrom(body, card);
}

// Through the canvas, wherever it is; a canvas in its own window has no command target above it, so the main window
// gets the key itself.
bool AllEqsHost::relayKey(const juce::KeyPress& key) {
    if (stepKey(key))
        return true;
    if (makeAppShortcutRelay(&editor_)(key))
        return true;
    const auto* shortcuts = keys_.getShortcutManager();
    if (editor_.findParentComponentOfClass<juce::ApplicationCommandTarget>() != nullptr || mainWindow_ == nullptr ||
        shortcuts == nullptr || !isWindowForwardableShortcut(*shortcuts, key))
        return false;
    juce::MessageManager::callAsync([target = mainWindow_, key] {
        if (target != nullptr)
            target->keyPressed(key);
    });
    return true;
}

void AllEqsHost::gesture(bool begins) {
    if (undo_ == nullptr)
        return;
    auto& graph = editor_.getAudioEngine().getGraph();
    if (begins)
        gesture_ = undo_->beginGesture(graph);
    else if (gesture_ != nullptr)
        undo_->endGesture(graph, gesture_);
}

} // namespace synth::ui
