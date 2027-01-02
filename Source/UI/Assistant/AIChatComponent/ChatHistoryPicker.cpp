#include "UI/Assistant/AIChatComponent/ChatHistoryPicker.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::chat_history {

namespace {

constexpr int kFooterHeight = 30;
constexpr int kClearButtonWidth = 120;

using synth::ui::ModMatrixPicker;

// The strip under the list. A parentless call-out does not inherit the app's look, so its colours come from the theme.
class ClearStrip : public juce::Component {
public:
    explicit ClearStrip(std::function<void()> onPressed) {
        setComponentID("aiHistoryClearStrip");
        clear_.setButtonText("Clear my history");
        clear_.setTitle("Clear my history");
        clear_.setTooltip("Delete every saved conversation. You are asked to confirm first.");
        clear_.setComponentID("aiHistoryClear");
        clear_.onClick = std::move(onPressed);
        addAndMakeVisible(clear_);
    }

    juce::TextButton& button() { return clear_; }

    // The rows now listed, in row order: shared with the picker's callbacks, replaced in place when the rows change.
    std::shared_ptr<std::vector<Entry>> rows = std::make_shared<std::vector<Entry>>();

    void resized() override { clear_.setBounds(getLocalBounds().removeFromRight(kClearButtonWidth)); }

    void paint(juce::Graphics& g) override {
        g.setColour(synth::theme::themeOf(*this).colors.border);
        g.drawHorizontalLine(0, 0.0f, (float)getWidth());
    }

private:
    juce::TextButton clear_;
};

ModMatrixPicker* asPicker(juce::Component& c) { return dynamic_cast<ModMatrixPicker*>(&c); }

// Runs `onClosed` when the last reference goes: the picker holds one in its properties, so it fires as the popover
// content is deleted, which every way of closing ends in.
struct ClosedSentinel : juce::ReferenceCountedObject {
    explicit ClosedSentinel(std::function<void()> callback)
        : onClosed(std::move(callback)) {}
    ~ClosedSentinel() override {
        if (onClosed)
            onClosed();
    }
    std::function<void()> onClosed;
};

// The second line says the project the chat built, then the date; a chat that built none shows the date alone.
juce::String detailFor(const Entry& entry) {
    return entry.project.isNotEmpty() ? entry.project + ", " + entry.date : entry.date;
}

std::vector<ModMatrixPicker::Item> itemsFor(const std::vector<Entry>& entries) {
    std::vector<ModMatrixPicker::Item> items;
    items.reserve(entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        ModMatrixPicker::Item item;
        item.id = (int)i + 1;
        item.text = entries[i].title.isNotEmpty() ? entries[i].title : juce::String("Untitled");
        item.detail = detailFor(entries[i]);
        if (entries[i].pinned)
            item.tag = "Pinned";
        items.push_back(std::move(item));
    }
    if (items.empty()) {
        ModMatrixPicker::Item none;
        none.id = -1;
        none.text = "No saved conversations";
        none.enabled = false;
        items.push_back(std::move(none));
    }
    return items;
}

std::function<void(juce::PopupMenu&, const std::optional<juce::Rectangle<int>>&)>& launcher() {
    static std::function<void(juce::PopupMenu&, const std::optional<juce::Rectangle<int>>&)> hook;
    return hook;
}

const Entry* entryFor(const std::vector<Entry>& rows, int itemId) {
    return itemId >= 1 && (size_t)itemId <= rows.size() ? &rows[(size_t)itemId - 1] : nullptr;
}

// Starts the inline rename of row `itemId`: the typed name goes to onRename, which saves it and refreshes the rows.
void startRename(ModMatrixPicker& picker, const std::shared_ptr<std::vector<Entry>>& rows, int itemId,
                 const Hooks& hooks) {
    const auto* entry = entryFor(*rows, itemId);
    if (entry == nullptr)
        return;
    const auto chatId = entry->id;
    auto onRename = hooks.onRename;
    picker.beginRowEdit(itemId, entry->title, [chatId, onRename](const juce::String& name) {
        if (onRename)
            onRename(chatId, name);
    });
}

// What a row's right-click and Shift+F10 open. Each item acts on the chat the row was listed with.
juce::PopupMenu menuFor(ModMatrixPicker& picker, const std::shared_ptr<std::vector<Entry>>& rows, int itemId,
                        const Hooks& hooks) {
    juce::PopupMenu menu;
    const auto* entry = entryFor(*rows, itemId);
    if (entry == nullptr)
        return menu;
    const auto chatId = entry->id;
    const bool pinned = entry->pinned;
    juce::Component::SafePointer<ModMatrixPicker> safe(&picker);
    menu.addItem("Rename", [safe, rows, itemId, hooks] {
        if (safe != nullptr)
            startRename(*safe, rows, itemId, hooks);
    });
    menu.addItem(pinned ? "Unpin" : "Pin to top", [chatId, pinned, hooks] {
        if (hooks.onPin)
            hooks.onPin(chatId, !pinned);
    });
    menu.addSeparator();
    synth::ui::addDestructiveItem(menu, "Delete this chat", [chatId, hooks] {
        if (hooks.onDeleteOne)
            hooks.onDeleteOne(chatId);
    });
    return menu;
}

void showRowMenu(ModMatrixPicker& picker, const std::shared_ptr<std::vector<Entry>>& rows, int itemId,
                 const std::optional<juce::Rectangle<int>>& anchor, const Hooks& hooks) {
    auto menu = menuFor(picker, rows, itemId, hooks);
    if (menu.getNumItems() == 0)
        return;
    if (launcher()) {
        launcher()(menu, anchor);
        return;
    }
    menu.showMenuAsync(synth::ui::contextMenuOptions(anchor));
}

} // namespace

std::vector<Entry> orderedEntries(const std::vector<Entry>& entries) {
    auto ordered = entries;
    std::stable_partition(ordered.begin(), ordered.end(), [](const Entry& e) { return e.pinned; });
    return ordered;
}

std::unique_ptr<juce::Component> makePicker(const std::vector<Entry>& entries, Hooks hooks) {
    auto strip = std::make_unique<ClearStrip>(nullptr);
    // The rows are shared with the strip, which the picker owns: the picker outlives the caller's list.
    auto rows = strip->rows;
    *rows = orderedEntries(entries);
    auto onOpen = hooks.onOpen;
    auto picker = std::make_unique<ModMatrixPicker>("chat", itemsFor(*rows), 0, [rows, onOpen](int id) {
        if (const auto* entry = entryFor(*rows, id); entry != nullptr && onOpen)
            onOpen(entry->id);
    });
    picker->setComponentID("aiHistoryList");
    picker->setAccessibleNames("Saved conversations", "Search saved conversations");
    picker->setSearchPlaceholder("Search conversations...");

    auto* raw = picker.get();
    picker->onRowMenu = [raw, rows, hooks](int id, const std::optional<juce::Rectangle<int>>& anchor) {
        showRowMenu(*raw, rows, id, anchor, hooks);
    };
    picker->onRowRename = [raw, rows, hooks](int id) { startRename(*raw, rows, id, hooks); };
    auto onClear = hooks.onClear;
    strip->button().onClick = [raw, onClear] {
        // dismiss() closes the call-out, which deletes this very button: run the callback on the next turn.
        raw->dismiss();
        juce::MessageManager::callAsync([onClear] {
            if (onClear)
                onClear();
        });
    };
    picker->setFooter(std::move(strip), kFooterHeight);
    if (hooks.onClosed)
        picker->getProperties().set("closedSentinel", juce::var(new ClosedSentinel(hooks.onClosed)));
    return picker;
}

void setEntries(juce::Component& picker, const std::vector<Entry>& entries) {
    auto* p = asPicker(picker);
    if (p == nullptr)
        return;
    const auto ordered = orderedEntries(entries);
    if (auto* strip = dynamic_cast<ClearStrip*>(p->getFooter()))
        *strip->rows = ordered;
    p->setItems(itemsFor(ordered));
}

int listedCountForTest(juce::Component& picker) {
    auto* p = asPicker(picker);
    if (p == nullptr)
        return 0;
    return (int)p->getVisibleItemTextsForTest().size();
}

int builtRowCountForTest(juce::Component& picker) {
    auto* p = asPicker(picker);
    return p != nullptr ? p->getRowComponentCountForTest() : 0;
}

std::vector<juce::String> visibleTitlesForTest(juce::Component& picker) {
    auto* p = asPicker(picker);
    return p != nullptr ? p->getVisibleItemTextsForTest() : std::vector<juce::String>{};
}

std::vector<juce::String> visibleDatesForTest(juce::Component& picker) {
    auto* p = asPicker(picker);
    return p != nullptr ? p->getVisibleItemDetailsForTest() : std::vector<juce::String>{};
}

bool sendKeyForTest(juce::Component& picker, const juce::KeyPress& key) {
    auto* p = asPicker(picker);
    return p != nullptr && p->sendKeyForTest(key);
}

void chooseRowForTest(juce::Component& picker, int visibleIndex) {
    if (auto* p = asPicker(picker))
        p->chooseVisibleItemForTest(visibleIndex);
}

void pressClearForTest(juce::Component& picker) {
    auto* p = asPicker(picker);
    if (p == nullptr || p->getFooter() == nullptr)
        return;
    if (auto* strip = dynamic_cast<ClearStrip*>(p->getFooter()))
        strip->button().triggerClick();
}

int heightForTest(juce::Component& picker) { return picker.getHeight(); }

std::vector<juce::String> listedIdsForTest(juce::Component& picker) {
    std::vector<juce::String> ids;
    if (auto* p = asPicker(picker))
        if (auto* strip = dynamic_cast<ClearStrip*>(p->getFooter()))
            for (const auto& row : *strip->rows)
                ids.push_back(row.id);
    return ids;
}

juce::PopupMenu rowMenuForTest(juce::Component& picker, int visibleIndex) {
    auto* p = asPicker(picker);
    auto* strip = p != nullptr ? dynamic_cast<ClearStrip*>(p->getFooter()) : nullptr;
    if (strip == nullptr)
        return {};
    // The hooks of the picker's own menu are the ones captured by its onRowMenu: capture the menu it would show.
    juce::PopupMenu captured;
    auto previous = launcher();
    launcher() = [&captured](juce::PopupMenu& menu, const std::optional<juce::Rectangle<int>>&) { captured = menu; };
    p->rightClickVisibleItemForTest(visibleIndex);
    launcher() = previous;
    return captured;
}

void rightClickRowForTest(juce::Component& picker, int visibleIndex) {
    if (auto* p = asPicker(picker))
        p->rightClickVisibleItemForTest(visibleIndex);
}

juce::TextEditor* renameEditorForTest(juce::Component& picker) {
    auto* p = asPicker(picker);
    return p != nullptr ? p->getRowEditorForTest() : nullptr;
}

void finishRenameForTest(juce::Component& picker, bool commit) {
    if (auto* p = asPicker(picker))
        p->finishRowEditForTest(commit);
}

std::function<void(juce::PopupMenu&, const std::optional<juce::Rectangle<int>>&)>& menuLauncherForTest() {
    return launcher();
}

} // namespace synth::chat_history
