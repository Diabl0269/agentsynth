// MainComponentCommands.cpp — MainComponent's juce::ApplicationCommandTarget implementation:
// paint() plus the getAllCommands/getCommandInfo/perform trio (kept together — see the class's
// own comment on why they must not be split). All three are table lookups over
// commandTable() (MainComponentCommandTable.cpp) rather than a per-command switch — see that
// file for the table itself, the named perform() bodies, and the isActive predicates.
// After them, forwardGlobalSurfaceKey(): the last step of keyPressed, which runs a global surface key on the area
// it belongs to. MainComponent is declared in MainComponent.h; the rest of its implementation lives in the
// sibling MainComponent*.cpp units next to this one.
#include "MainComponent.h"
#include "MainComponentAISelection.h"
#include "ShortcutManager/ShortcutScope.h"
#include "ToastHost.h"
#include "UI/Graph/ProjectLoad/ProjectLoadPipeline.h"
#include "UI/Library/LibrarySidebarViews.h"
#include "UI/PianoRoll/VelocityLane/PianoRollVelocityLane.h"
#include "UI/Timeline/TimelinePanelComponent/ClipEditorReach.h"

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
juce::String sectionStateWord(MixerPanelComponent& mixer, const juce::String& actionId);
} // namespace synth::ui

namespace {
// Whether the key started inside `root`: then `root` has already had its turn at it on the way up.
bool startedInside(const juce::Component& root) {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    return focused != nullptr && (focused == &root || root.isParentOf(focused));
}
} // namespace

// Runs the first global action bound to `key` on its owner, shown or not. A key never refuses because its owner is
// closed: the AI panel's keys open the panel first (their result lives inside it); every other key acts on the hidden
// owner, and a toast says what it did with a button that shows the area, unless the action said so itself (the
// timeline's own messages) or it is a cursor glide (a held key; the transport readout shows the move). A key the
// owner cannot act on (a scale filter with no clip open) goes on, as it always did. Last, a key of the clip editor that
// is on screen runs there; with the editor hidden it is let go without a word.
bool MainComponent::forwardGlobalSurfaceKey(const juce::KeyPress& key) {
    for (const auto& action : synth::globalActionsForKey(shortcutManager, key)) {
        const auto scope = *synth::shortcutScopeOf(action);
        juce::Component* root = nullptr;
        std::function<bool()> run;
        juce::String said;          // what a closed owner's key left, in words, when it is more than the action's name
        std::function<void()> show; // brings the owner on screen; empty when nothing would show it better
        juce::String showLabel;
        bool open = false;
        switch (scope.owner) {
        case KeyOwner::timeline:
            root = &timelinePanel;
            open = bottomDock.isTimelineShowing();
            run = [this, key] { return timelinePanel.keyPressed(key); };
            // The strip and the readout are off screen, so a tool key and a locator jump name what they did.
            if (action.startsWith("timelineTool"))
                said = "Tool: " + action.fromFirstOccurrenceOf("timelineTool", false, false);
            else if (action.startsWith("timelineJumpToLocator"))
                said = "Cursor: locator " + action.getLastCharacters(1);
            show = [this] { showBottomDockTab(Tab::Timeline); };
            showLabel = "Show timeline";
            break;
        case KeyOwner::pianoRoll:
            root = &timelinePanel.getPianoRoll();
            open = bottomDock.isTimelineShowing() && timelinePanel.getPianoRoll().isOpen();
            run = [this, key, &said, action] {
                const bool ran = timelinePanel.getPianoRoll().keyPressed(key);
                auto& roll = timelinePanel.getPianoRoll();
                if (action == "pianoRollToggleVelocityLane")
                    said = juce::String("Velocity lane ") + (roll.isVelocityLaneVisible() ? "on" : "off");
                else if (action == "pianoRollNextLane")
                    said = roll.getVelocityLane().shownLaneName();
                else if (action == "pianoRollToggleScaleFilter")
                    said = juce::String("Scale filter ") + (roll.isScaleFilterOn() ? "on" : "off");
                return ran;
            };
            if (!bottomDock.isTimelineShowing()) {
                show = [this] { showBottomDockTab(Tab::Timeline); };
                showLabel = "Show timeline";
            }
            break;
        case KeyOwner::mixer:
            root = &synth::ui::asComponent(bottomDock.getMixerPanel());
            open = bottomDock.isMixerShowing() || mixerPlacement_.isOwnPanelShowing();
            run = [this, key, &said, action] {
                const bool ran = synth::ui::asComponent(bottomDock.getMixerPanel()).keyPressed(key);
                said = synth::ui::sectionStateWord(bottomDock.getMixerPanel(), action);
                return ran;
            };
            show = [this] { showBottomDockTab(Tab::Mixer); };
            showLabel = "Show mixer";
            break;
        case KeyOwner::aiPanel:
            root = &aiChatComponent;
            open = isAiPanelVisible;
            run = [this, key, ask = action == "aiAskAboutSelection", wasOpen = isAiPanelVisible,
                   control = action == "aiAskAboutSelection" ? focusedControlPin() : std::nullopt] {
                if (!ask)
                    return aiChatComponent.handleTitleBarShortcut(key);
                toggleAISelectionContext(aiChatComponent, control, wasOpen);
                return true;
            };
            break;
        case KeyOwner::soundBrowser:
            root = &librarySidebar_->getSounds();
            open = isLibraryVisible && librarySidebar_->getView() == synth::ui::SidebarView::Sounds;
            run = [this, key, &said, &open] {
                if (open)
                    return librarySidebar_->getSounds().keyPressed(key);
                said =
                    librarySidebar_->getSounds().togglePreviewReportingState(); // the key says what it did or why not
                return true;
            };
            show = [this] {
                if (!isLibraryVisible || librarySidebar_->getView() != synth::ui::SidebarView::Sounds)
                    toggleLibraryView(synth::ui::SidebarView::Sounds);
            };
            showLabel = "Show Sounds";
            break;
        case KeyOwner::audioClipEditor: // owns only visible-editor keys, run below
        case KeyOwner::none:
            break;
        }
        if (root == nullptr || startedInside(*root))
            continue;
        if (!open && scope.whenClosed == synth::WhenOwnerClosed::opensOwner && toggleAiPanelButton.onClick)
            toggleAiPanelButton.onClick();
        const int toastsBefore = toast_ ? toast_->shownCount() : 0;
        if (scope.owner == KeyOwner::timeline)
            timelinePanel.setKeyedWhileClosed(!open);
        const bool ran = run();
        timelinePanel.setKeyedWhileClosed(false);
        if (!ran) {
            // With no locators to jump to the key says so.
            if (!open && action.startsWith("timelineJumpToLocator") && toast_) {
                toast_->show(synth::ToastSurface::canvas, "No loop locators set", showLabel, show, "Open the timeline");
                return true;
            }
            continue;
        }
        const bool silent = action.startsWith("timelineGlide"); // a held key: a toast per step would only flicker
        if (!open && scope.whenClosed == synth::WhenOwnerClosed::acts && !silent && toast_ &&
            toast_->shownCount() == toastsBefore)
            toast_->show(synth::ToastSurface::canvas,
                         said.isNotEmpty() ? said : ShortcutManager::getActionDescription(action), showLabel, show,
                         showLabel);
        return true;
    }
    return bottomDock.isTimelineShowing() && synth::ui::runKeyOnOpenClipEditor(timelinePanel, shortcutManager, key);
}
