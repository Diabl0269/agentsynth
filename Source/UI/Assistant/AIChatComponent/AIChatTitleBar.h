#pragma once

// AIChatTitleBar.h -- the AI panel's title bar: the Synthy mark and name on the left, four icon buttons on the
// right (New chat, History, Knowledge, Export chat), and the usage widget between them, right-aligned in its slot. The
// panel owns the bar and wires its callbacks; the bar owns how it looks, its keys and its tooltips.
#include "UI/Assistant/AIChatComponent/UsageWidget.h"
#include "UI/Layout/IconButton.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class ShortcutManager;

namespace synth {

class AIChatTitleBar
    : public juce::Component
    , private juce::ChangeListener {
public:
    static constexpr int kHeight = 38;
    static constexpr int kLogoSize = 32;
    static constexpr int kButtonSize = 28;
    static constexpr int kGap = 4;

    // The rebindable actions behind the three buttons (ShortcutCategory::AIChat).
    static constexpr const char* kNewChatAction = "aiNewChat";
    static constexpr const char* kHistoryAction = "aiHistory";
    static constexpr const char* kExportAction = "aiExportChat";
    // The panel's one key with no button: puts the selection back above the field (AIChatComponentSelection.h).
    static constexpr const char* kAskSelectionAction = "aiAskAboutSelection";
    // Point at something in the project (the + menu and its key); also with no button.
    static constexpr const char* kPointAction = "aiPoint";
    // Up in an empty message box edits the last message sent; read by the box's keys, not by handleShortcut.
    static constexpr const char* kEditLastAction = "aiEditLastMessage";

    AIChatTitleBar();
    ~AIChatTitleBar() override;

    /** Run when the matching button is pressed (click, Return, Space) or its shortcut fires. */
    std::function<void()> onNewChat;
    std::function<void()> onHistory;
    std::function<void()> onKnowledge; // opens the Knowledge card; it has no rebindable key
    std::function<void()> onExport;
    /** The ask-about-selection key fired; and the keys were rebound (the selection chips name that key). */
    std::function<void()> onAskAboutSelection;
    std::function<void()> onKeysChanged;
    /** The Point key fired (starts Point mode, or leaves it). */
    std::function<void()> onPoint;

    /** The manager whose live bindings the tooltips name; null names the factory keys. Rebinding refreshes them. */
    void setShortcutManager(ShortcutManager* shortcuts);

    synth::ui::IconButton& newChatButton() { return newChat_; }
    synth::ui::IconButton& historyButton() { return history_; }
    synth::ui::IconButton& knowledgeButton() { return knowledge_; }
    synth::ui::IconButton& exportButton() { return export_; }

    /** The usage widget in the slot; the panel gives it the account's UsageSummary and opens its card or sign-in. */
    UsageWidget& usageWidget() { return usage_; }

    /** The History button stays lit while its list is open. */
    void setHistoryLit(bool lit);
    bool isHistoryLit() const { return history_.getToggleState(); }
    /** Greyed with its reason in the tooltip while there is nothing to export. */
    void setExportEnabled(bool enabled);
    /** A sentence added to the History tooltip after its name and key (empty for none). */
    void setHistoryNote(const juce::String& note);

    /** The free stretch between the name and the icons, where the usage widget lands. Empty until the first layout. */
    juce::Rectangle<int> usageSlotBounds() const { return usageSlot_; }

    /** Runs the button's action as its shortcut would (and the ask-about-selection key). False for any other key. */
    bool handleShortcut(const juce::KeyPress& key);
    /** Whether `key` is the binding of rebindable action `actionId` now. */
    bool keyMatches(const char* actionId, const juce::KeyPress& key) const;
    /** The ask-about-selection key as a tooltip names it (Mac glyphs on the Mac). */
    juce::String askSelectionKeyText() const { return keyText(kAskSelectionAction); }
    /** The Point key as a tooltip or menu names it. */
    juce::String pointKeyText() const { return keyText(kPointAction); }

    void resized() override;
    void paint(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;

    /** The tooltip text each button shows now, for tests. */
    juce::String tooltipOf(synth::ui::IconButton& button) const { return button.getTooltip(); }

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { refreshTooltips(); }
    void refreshTooltips();
    juce::String keyText(const char* actionId) const;
    bool moveFocusAcross(int direction);
    void placeUsage();

    // History opens a list, so it takes Return and a click only: Space stays the transport's key (the key standards
    // sweep allows no popup from Space), as for the mixer's colour dot.
    class ReturnOnlyIconButton : public synth::ui::IconButton {
    public:
        using synth::ui::IconButton::IconButton;
        bool keyPressed(const juce::KeyPress& key) override {
            return !synth::ui::isPlainSpace(key) && synth::ui::IconButton::keyPressed(key);
        }
    };

    UsageWidget usage_;
    synth::ui::IconButton newChat_;
    ReturnOnlyIconButton history_;
    ReturnOnlyIconButton knowledge_; // opens a card, so Return and a click only, as History
    synth::ui::IconButton export_;
    struct ShortcutRef; // a weak reference, kept in the .cpp so this header does not pull ShortcutManager.h in
    ShortcutManager* shortcuts() const;
    std::unique_ptr<ShortcutRef> shortcutsRef_; // the app's manager can be gone first at teardown
    juce::String historyNote_;
    bool exportEnabled_ = false;
    juce::Rectangle<int> usageSlot_;
    juce::Rectangle<int> logoArea_;
    juce::Rectangle<int> nameArea_;
};

} // namespace synth
