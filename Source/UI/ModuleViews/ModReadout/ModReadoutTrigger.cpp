#include "ModReadoutTrigger.h"

#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModDot/ModDotPanelFrame.h"
#include "UI/Graph/ModDot/ModDotPanelLaunch.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/ScrolledOutOfView.h"

namespace synth::ui {

namespace {
const char* const kTip = "Each knob it moves and its value now";
const char* const kNoCableTip = "Connect a cable to use this";
const char* const kNoKnobTip = "No knob to show: these cables drive no knob";

// A tip already up goes at once: juce would otherwise leave it until the pointer next moves.
void hideShownTip(juce::Component& button) {
    // Each window's tip is a child of the component that owns it (the main component, a detached panel, a dialog).
    for (auto* parent = button.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
        for (auto* child : parent->getChildren())
            if (auto* tips = dynamic_cast<AppTooltipWindow*>(child))
                tips->hideTip();
}

// One panel at a time: opening another closes this one (a press outside the panel does too).
ModReadoutTrigger* openTrigger = nullptr;
} // namespace

namespace test_hooks {
std::function<void(std::unique_ptr<ModReadoutPanel>)>& modReadoutLauncherForTest() {
    static std::function<void(std::unique_ptr<ModReadoutPanel>)> hook;
    return hook;
}
} // namespace test_hooks

ModReadoutTrigger* openModReadout() { return openTrigger; }

void tickModReadout(GraphEditor& editor) {
    if (openTrigger != nullptr && &openTrigger->editor() == &editor)
        openTrigger->sync();
}

ModReadoutTrigger::ModReadoutTrigger(GraphEditor& editor, const juce::String& name)
    : CardIconToggle(Glyph::moves, name, kTip)
    , editor_(editor) {
    setComponentID("modReadoutButton");
    setClickingTogglesState(false); // lit while its panel is open, not by the click itself
    onClick = [this] { toggle(std::exchange(keyClick_, false)); };
}

ModReadoutTrigger::~ModReadoutTrigger() {
    onClick = nullptr;
    if (auto* frame = dynamic_cast<ModDotPanelFrame*>(frame_.getComponent()))
        frame->close();
    if (openTrigger == this)
        openTrigger = nullptr;
}

void ModReadoutTrigger::syncAvailability() {
    const auto q = query ? query() : ModReadoutQuery{};
    const bool usable = !modReadoutRows(editor_, q).empty();
    const char* tip = usable                                                                    ? kTip
                      : q.attenuverter.uid == 0 && modReadoutSourceHasCables(editor_, q.source) ? kNoKnobTip
                                                                                                : kNoCableTip;
    const auto title = modReadoutSourceTitle(editor_, q.source); // a rename shows on the next cable change
    setTitle(q.attenuverter.uid != 0 || title.isEmpty() ? "Show What This Cable Moves"
                                                        : "Show What " + title + " Moves");
    setButtonTooltip(*this, tip);
    setEnabled(usable);
    if (!usable)
        close();
}

juce::String ModReadoutTrigger::getTooltip() { return isOpen() ? juce::String() : CardIconToggle::getTooltip(); }

// A Return press arrives as a click on the next turn, so it is told apart here.
bool ModReadoutTrigger::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey && isOpen()) {
        close();
        return true;
    }
    if (key == juce::KeyPress::returnKey)
        keyClick_ = true;
    return CardIconToggle::keyPressed(key);
}

void ModReadoutTrigger::toggle(bool byKeyboard) {
    if (isOpen())
        close();
    else
        open(byKeyboard);
}

void ModReadoutTrigger::open(bool byKeyboard) {
    const auto q = query ? query() : ModReadoutQuery{};
    const auto rows = modReadoutRows(editor_, q);
    if (rows.empty())
        return;
    if (openTrigger != nullptr && openTrigger != this)
        openTrigger->close();
    // Clicked again while it fades out: the fade is cut short and the new panel takes the spot.
    if (auto* old = dynamic_cast<ModDotPanelFrame*>(frame_.getComponent()); old != nullptr && old->isClosing())
        old->finishClosingNow();

    const auto title = q.attenuverter.uid != 0 ? juce::String("This cable") : modReadoutSourceTitle(editor_, q.source);
    auto panel = std::make_unique<ModReadoutPanel>(title);
    panel->setRows(rows);
    panel->read = [safe = juce::Component::SafePointer<ModReadoutTrigger>(this)] {
        return safe != nullptr && safe->query ? modReadoutRows(safe->editor_, safe->query())
                                              : std::vector<ModReadoutRow>();
    };
    panel->onRowChosen =
        [safe = juce::Component::SafePointer<ModReadoutTrigger>(this)](juce::AudioProcessorGraph::NodeID card) {
            if (safe == nullptr)
                return;
            auto& editor = safe->editor_;
            safe->close();
            ModuleComponent::showModuleOnCanvas(editor, card); // the panel does not follow a pan, so it closes first
        };
    panel->onDismiss = [safe = juce::Component::SafePointer<ModReadoutTrigger>(this)] {
        if (safe != nullptr)
            safe->close();
    };
    panel_ = panel.get();
    closing_ = false;
    openTrigger = this;
    openedAt_ = localPointToGlobal(juce::Point<int>());
    setToggleState(true, juce::dontSendNotification);
    hideShownTip(*this);

    if (auto& launcher = test_hooks::modReadoutLauncherForTest()) {
        launcher(std::move(panel));
        return;
    }

    auto area = anchorArea ? anchorArea() : getScreenBounds();
    ModDotPanelLaunch options;
    options.appProperties = editor_.getModDot().host.appProperties;
    auto* raw = panel.get();
    auto* frame = launchInFrame(std::move(panel), *this, area, options);
    if (frame == nullptr)
        return panelGone();
    frame_ = frame;
    // A button in a dialog window: with no room beside it the panel overlaps the dialog, and must stay above it.
    if (findParentComponentOfClass<juce::DialogWindow>() != nullptr)
        frame->setAlwaysOnTop(true);
    frame->keepOpenOnPressAt = [safe = juce::Component::SafePointer<ModReadoutTrigger>(this)](juce::Point<int> p) {
        return safe != nullptr && safe->keepOpenAt && safe->keepOpenAt(p);
    };
    if (onAppShortcut)
        frame->onAppShortcut = onAppShortcut;
    frame->onClosed = [closed = frame->onClosed, raw = juce::Component::SafePointer<ModReadoutPanel>(raw),
                       safe = juce::Component::SafePointer<ModReadoutTrigger>(this)] {
        // Esc, a press outside and the owner all end here; a panel already replaced says nothing.
        if (safe != nullptr && raw != nullptr && safe->panel_.getComponent() == raw.getComponent())
            safe->panelGone();
        if (closed)
            closed();
    };
    if (byKeyboard)
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ModReadoutPanel>(raw)] {
            if (safe != nullptr)
                safe->focusFirstRow();
        });
}

void ModReadoutTrigger::close() {
    if (panel_ == nullptr || closing_)
        return;
    closing_ = true;
    const bool hadKeys = panel_->hasKeyboardFocus(true);
    setToggleState(false, juce::dontSendNotification);
    if (openTrigger == this)
        openTrigger = nullptr;
    if (auto* frame = dynamic_cast<ModDotPanelFrame*>(frame_.getComponent()))
        frame->close();
    if (hadKeys)
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ModReadoutTrigger>(this)] {
            if (safe != nullptr && safe->isShowing())
                safe->grabKeyboardFocus();
        });
}

// The frame closed by itself (Esc, a press outside): the same tidy-up, and the keys come back when it had them.
void ModReadoutTrigger::panelGone() {
    if (!closing_) {
        const bool hadKeys = panel_ != nullptr && panel_->hasKeyboardFocus(true);
        setToggleState(false, juce::dontSendNotification);
        if (hadKeys)
            grabKeyboardFocus();
    }
    closing_ = true;
    if (openTrigger == this)
        openTrigger = nullptr;
}

void ModReadoutTrigger::sync() {
    auto* shown = panel();
    if (shown == nullptr) {
        if (openTrigger == this)
            openTrigger = nullptr;
        setToggleState(false, juce::dontSendNotification);
        return;
    }
    // Nothing is read for a button that is hidden or scrolled out of view, and a panel does not follow a pan.
    if (!isVisible() || isScrolledOutOfView(*this) || localPointToGlobal(juce::Point<int>()) != openedAt_) {
        close();
        return;
    }
    const auto rows = modReadoutRows(editor_, query ? query() : ModReadoutQuery{});
    if (rows.empty())
        close();
    else if (shown->setRows(rows))
        shown->follow();
}

} // namespace synth::ui
