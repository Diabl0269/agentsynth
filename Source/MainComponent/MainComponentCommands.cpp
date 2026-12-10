// MainComponentCommands.cpp — MainComponent's juce::ApplicationCommandTarget implementation:
// paint() plus the getAllCommands/getCommandInfo/perform trio (kept together — see the class's
// own comment on why they must not be split). All three are table lookups over
// commandTable() (MainComponentCommandTable.cpp) rather than a per-command switch — see that
// file for the table itself, the named perform() bodies, and the isActive predicates.
// After them, forwardGlobalSurfaceKey(): the last step of keyPressed, which runs a global surface key on the area
// it belongs to. MainComponent is declared in MainComponent.h; the rest of its implementation lives in the
// sibling MainComponent*.cpp units next to this one.
#include "MainComponent.h"
#include "ShortcutManager/ShortcutScope.h"
#include "ToastHost.h"
#include "UI/Graph/ProjectLoad/ProjectLoadPipeline.h"
#include "UI/Library/LibrarySidebarViews.h"

//==============================================================================
void MainComponent::paint(juce::Graphics& g) {
    // (Our component is opaque, so we must completely fill the background with a
    // solid colour)
    g.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));
}

void MainComponent::syncWindowBackground() {
    if (auto* window = findParentComponentOfClass<juce::ResizableWindow>())
        window->setBackgroundColour(lookAndFeel->getTheme().colors.bg0);
}

void MainComponent::getAllCommands(juce::Array<juce::CommandID>& commands) {
    for (const auto& spec : commandTable())
        commands.add(spec.id);
}

void MainComponent::getCommandInfo(juce::CommandID commandID, juce::ApplicationCommandInfo& result) {
    for (const auto& spec : commandTable()) {
        if (spec.id != commandID)
            continue;
        // name == nullptr means the block's display name is derived from its actionId (the
        // snap/zoom command blocks, which share one description/category per block) — see
        // ShortcutManager::getActionDescription.
        const juce::String name =
            spec.name != nullptr ? juce::String(spec.name) : ShortcutManager::getActionDescription(spec.actionId);
        result.setInfo(name, spec.description, spec.category, 0);
        if (spec.actionId != nullptr) {
            auto kp = shortcutManager.getBinding(spec.actionId);
            result.addDefaultKeypress(kp.getKeyCode(), kp.getModifiers());
        }
        result.setActive(spec.isActive ? spec.isActive(*this) : true);
        return;
    }
}

bool MainComponent::perform(const InvocationInfo& info) {
    for (const auto& spec : commandTable()) {
        if (spec.id != info.commandID)
            continue;
        if (projectLoad_ != nullptr && projectLoad_->refusesCommand(spec.category)) // edits wait for a slow load
            return true;
        return spec.run(*this);
    }
    return false;
}

//==============================================================================
// After the commands, the global surface keys: a key that clashes with nothing in the focused area works from anywhere
// (docs/control/shortcuts-key-scope.md). MainComponent::keyPressed is the last stop of every key: JUCE bubbles
// an unhandled key up the parents, so a key that gets here was not wanted by the focused area (a text field types its
// digits, a knob's type-in takes its digit, a track row keeps M/S/R). Commands are dispatched first; then a global
// surface action bound to the key runs on its owner (the timeline's tool digits, J, P, F; the mixer's section toggles;
// the AI panel's keys; the Sounds preview key). Which actions are global is the scope table's (ShortcutScope.cpp).
using synth::KeyOwner;
using Tab = synth::ui::BottomDockComponent::Tab;

namespace synth::ui {
// The mixer panel as the component it is (MainComponentPanels.cpp): this unit stays clear of the mixer's headers, which
// reach as many files as the header-reach cap allows.
juce::Component& asComponent(MixerPanelComponent& mixer);
} // namespace synth::ui

namespace {
// Whether the key started inside `root`: then `root` has already had its turn at it on the way up.
bool startedInside(const juce::Component& root) {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    return focused != nullptr && (focused == &root || root.isParentOf(focused));
}
} // namespace

// Runs the first global action bound to `key` whose owner shows. A timeline key that needs the view with the timeline
// off screen says the timeline is closed and offers to show it, the way the timeline-only commands do
// (announceClosedTimelineKey), so the tool never changes where nobody can see it and the key never does nothing
// silently. Another owner that is not open lets the key go, since it has nothing on screen to act on.
bool MainComponent::forwardGlobalSurfaceKey(const juce::KeyPress& key) {
    const auto toastClosedTimeline = [this](const juce::String& message) {
        if (toast_)
            toast_->show(
                synth::ToastSurface::canvas, message, "Show timeline",
                [safe = juce::Component::SafePointer(this)] {
                    if (safe != nullptr)
                        safe->showBottomDockTab(Tab::Timeline);
                },
                "Open the timeline");
    };
    for (const auto& action : synth::globalActionsForKey(shortcutManager, key)) {
        const auto owner = synth::shortcutScopeOf(action)->owner;
        juce::Component* root = nullptr;
        std::function<bool()> run;
        bool open = false;
        switch (owner) {
        case KeyOwner::timeline:
            root = &timelinePanel;
            open = bottomDock.isTimelineShowing();
            run = [this, key] { return timelinePanel.keyPressed(key); };
            if (!open && !startedInside(*root)) {
                // A key that only moves the cursor does its job; with no locators to move to it says so.
                if (!synth::globalKeyNeedsView(action)) {
                    if (run())
                        return true;
                    if (action.startsWith("timelineJumpToLocator")) {
                        toastClosedTimeline("No loop locators set");
                        return true;
                    }
                    continue;
                }
                toastClosedTimeline("Timeline is closed");
                return true;
            }
            break;
        case KeyOwner::pianoRoll:
            root = &timelinePanel.getPianoRoll();
            open = bottomDock.isTimelineShowing() && timelinePanel.getPianoRoll().isOpen();
            run = [this, key] { return timelinePanel.getPianoRoll().keyPressed(key); };
            break;
        case KeyOwner::mixer:
            root = &synth::ui::asComponent(bottomDock.getMixerPanel());
            open = bottomDock.isMixerShowing() || mixerPlacement_.isOwnPanelShowing();
            run = [this, key] { return synth::ui::asComponent(bottomDock.getMixerPanel()).keyPressed(key); };
            break;
        case KeyOwner::aiPanel:
            root = &aiChatComponent;
            open = isAiPanelVisible;
            run = [this, key] { return aiChatComponent.handleTitleBarShortcut(key); };
            break;
        case KeyOwner::soundBrowser:
            root = &librarySidebar_->getSounds();
            open = isLibraryVisible && librarySidebar_->getView() == synth::ui::SidebarView::Sounds;
            run = [this, key] { return librarySidebar_->getSounds().keyPressed(key); };
            break;
        case KeyOwner::none:
            break;
        }
        if (root == nullptr || !open || startedInside(*root))
            continue;
        if (run())
            return true;
    }
    return false;
}
