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

std::function<bool(std::optional<juce::Point<int>>, bool)>& clipDragHandler() {
    static std::function<bool(std::optional<juce::Point<int>>, bool)> instance;
    return instance;
}

void append(juce::PopupMenu& menu, std::function<void()> onPick) {
    menu.addSeparator();
    juce::PopupMenu::Item item("Ask Synthy about this");
    if (const auto& key = keyProvider(); key != nullptr)
        item.shortcutKeyDescription = key();
    item.action = std::move(onPick);
    menu.addItem(std::move(item));
}
} // namespace

void setHandler(std::function<void(const Request&)> newHandler) {
    handler() = std::move(newHandler);
    if (handler() == nullptr)
        clipDragHandler() = nullptr; // wired with it, and it holds the same chat
}
void setKeyTextProvider(std::function<juce::String()> provider) { keyProvider() = std::move(provider); }
bool isWired() { return handler() != nullptr; }

void setClipDragHandler(std::function<bool(std::optional<juce::Point<int>>, bool)> newHandler) {
    clipDragHandler() = std::move(newHandler);
}
bool clipDrag(std::optional<juce::Point<int>> screen, bool release) {
    return clipDragHandler() != nullptr && clipDragHandler()(screen, release);
}

void ask(const Request& request) {
    if (handler() != nullptr)
        handler()(request);
}

juce::String controlLabel(const juce::String& controlName, const juce::String& ownerName) {
    const auto control = selectionctx::oneLine(controlName);
    const auto owner = selectionctx::oneLine(ownerName);
    return owner.isEmpty() ? control : control + " on " + owner;
}

void appendItem(juce::PopupMenu& menu, selectionctx::Kind kind, std::function<void()> selectFirst) {
    if (!isWired())
        return;
    append(menu, [kind, selectFirst = std::move(selectFirst)] {
        if (selectFirst)
            selectFirst();
        ask({kind, std::nullopt});
    });
}

void appendControlItem(juce::PopupMenu& menu, const juce::String& controlName, const juce::String& ownerName,
                       const juce::String& id) {
    if (!isWired())
        return;
    const auto label = controlLabel(controlName, ownerName);
    if (label.isEmpty())
        return;
    auto pin = *selectionctx::pinnedPart(label);
    pin.id = id;
    append(menu, [pin] { ask({std::nullopt, pin}); });
}

} // namespace synth::ui::asksynthy
