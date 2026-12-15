#include "UI/Assistant/AskSynthyMenu.h"

// Concern: the one shared menu item and the one handler behind it. The surfaces only say what the click means (which
// part joins the selection, or which control is meant); opening the panel is the app's.

namespace synth::ui::asksynthy {

namespace {
std::function<void(const Request&)>& handler() {
    static std::function<void(const Request&)> instance;
    return instance;
}
std::function<juce::String()>& keyProvider() {
    static std::function<juce::String()> instance;
    return instance;
}

void append(juce::PopupMenu& menu, std::function<void()> onPick) {
    menu.addSeparator();
    juce::PopupMenu::Item item("Ask Synthy about this");
    item.itemID = 0;
    if (const auto& key = keyProvider(); key != nullptr)
        item.shortcutKeyDescription = key();
    item.action = std::move(onPick);
    menu.addItem(std::move(item));
}
} // namespace

void setHandler(std::function<void(const Request&)> newHandler) { handler() = std::move(newHandler); }
void setKeyTextProvider(std::function<juce::String()> provider) { keyProvider() = std::move(provider); }
bool isWired() { return handler() != nullptr; }

void ask(const Request& request) {
    if (handler() != nullptr)
        handler()(request);
}

juce::String controlLabel(const juce::String& controlName, const juce::String& ownerName) {
    const auto control = selectionctx::oneLine(controlName);
    const auto owner = selectionctx::oneLine(ownerName);
    return owner.isEmpty() ? control : control + " on " + owner;
}

void appendItem(juce::PopupMenu& menu, std::function<void()> selectFirst) {
    if (!isWired())
        return;
    append(menu, [selectFirst = std::move(selectFirst)] {
        if (selectFirst)
            selectFirst();
        ask({});
    });
}

void appendControlItem(juce::PopupMenu& menu, const juce::String& controlName, const juce::String& ownerName) {
    if (!isWired())
        return;
    const auto label = controlLabel(controlName, ownerName);
    if (label.isEmpty())
        return;
    append(menu, [label] { ask({selectionctx::pinnedPart(label)}); });
}

} // namespace synth::ui::asksynthy
