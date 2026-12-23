// Concern: the Mod Matrix source picker's create rows (see ModMatrixPickerCreate.h), and a picker row's own menu
// (right-click, Shift+F10) with the inline rename field over a row. Both live here so ModMatrixPicker.h is included by
// one unit fewer (scripts/check-header-reach.sh).
#include "UI/Graph/ModMatrixPickerCreate.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModSourceCatalog.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/SearchPillField.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <iterator>

namespace synth::ui {

namespace {
// Clear of the (node uid << 8 | channel) ids of real sources and of the hosted-parameter ids above them.
constexpr int kCreateIdBase = 0x7D000000;

// "Create new LFO"; the merged envelope key reads as "envelope" like the timeline's "New envelope".
juce::String rowText(const NewModuleSource& type) {
    return "Create new " + (type.label == "Env" ? juce::String("envelope") : type.label);
}

// The middle of the largest strip of the editor the Mod Matrix panel leaves free, in canvas coordinates.
juce::Point<int> visibleFreeCentre(GraphEditor& editor) {
    const auto area = editor.getLocalBounds();
    auto free = area;
    if (editor.isModMatrixVisible()) {
        const auto panel = editor.getModMatrix().getBounds().getIntersection(area);
        const juce::Rectangle<int> strips[] = {area.withRight(panel.getX()), area.withLeft(panel.getRight()),
                                               area.withBottom(panel.getY()), area.withTop(panel.getBottom())};
        free = *std::max_element(std::begin(strips), std::end(strips), [](const auto& a, const auto& b) {
            return a.getWidth() * a.getHeight() < b.getWidth() * b.getHeight();
        });
        if (panel.isEmpty())
            free = area;
    }
    const auto visible = editor.getVisibleCanvasRect();
    return {
        juce::roundToInt(visible.getX() + (float)free.getCentreX() * visible.getWidth() / (float)area.getWidth()),
        juce::roundToInt(visible.getY() + (float)free.getCentreY() * visible.getHeight() / (float)area.getHeight())};
}

ModuleComponent* cardFor(GraphEditor& editor, juce::AudioProcessorGraph::NodeID id) {
    for (auto* comp : editor.getModuleComponents())
        if (comp != nullptr && comp->getNodeId() == id)
            return comp;
    return nullptr;
}
} // namespace

std::vector<ModMatrixPicker::Item> createSourceItems() {
    std::vector<ModMatrixPicker::Item> items;
    int index = 0;
    for (const auto& type : newModuleSources()) {
        ModMatrixPicker::Item item;
        item.id = kCreateIdBase + index++;
        item.category = "Create";
        item.text = rowText(type);
        item.searchText = type.label + " " + type.aliases + " " + type.typeName;
        item.isNew = true;
        item.createsOnMatch = true;
        items.push_back(std::move(item));
    }
    return items;
}

std::optional<CreateSourcePick> createSourcePickFor(int id) {
    const auto& types = newModuleSources();
    const int index = id - kCreateIdBase;
    if (index < 0 || index >= (int)types.size())
        return std::nullopt;
    return CreateSourcePick{types[(size_t)index].typeName, types[(size_t)index].channel};
}

// The card is placed once it exists (its real size is known then) and enters inside the glide Scope, so it grows in
// like a card added from the library rather than popping.
juce::AudioProcessorGraph::NodeID createSourceModule(GraphEditor& editor, AppUndoManager* undo,
                                                     const CreateSourcePick& pick) {
    auto& graph = editor.getAudioEngine().getGraph();
    juce::AudioProcessorGraph::NodeID added;
    const auto mutation = [&] {
        auto processor = synth::AIStateMapper::createModule(pick.typeName);
        if (processor == nullptr)
            return;
        auto node = graph.addNode(std::move(processor));
        if (node == nullptr)
            return;
        synth::AIStateMapper::ensureNodeUuid(node.get());
        const auto centre = visibleFreeCentre(editor);
        node->properties.set("x", centre.x);
        node->properties.set("y", centre.y);
        added = node->nodeID;
        CardGlideAnimator::Scope glide(editor.getCardGlide());
        editor.updateComponents();
        if (auto* card = cardFor(editor, added)) {
            const auto size = card->getBounds();
            card->setTopLeftPosition(
                editor.resolvePlacement({centre.x - size.getWidth() / 2, centre.y - size.getHeight() / 2},
                                        size.getWidth(), size.getHeight(), added));
            editor.updateModulePosition(card);
            editor.getCardGlide().noteEnter(card, added.uid);
        }
    };
    if (undo != nullptr)
        undo->recordGraphAndMacroChange(graph, editor.getMacros(), mutation);
    else
        mutation();
    return added;
}

namespace {
constexpr int kEditorInset = 6;
constexpr int kEditorHeight = 24;
constexpr float kEditorFontSize = 13.0f;
} // namespace

// The row under the pointer is the highlighted one (hovering moves the highlight), so the caller's menu acts on it.
void ModMatrixPicker::requestRowMenu(int entryIndex, const std::optional<juce::Rectangle<int>>& anchor) {
    const auto& item = items_[(size_t)entries_[(size_t)entryIndex].item];
    if (item.enabled && onRowMenu)
        onRowMenu(item.id, anchor);
}

// Shift+F10 is the app's default open-context-menu key; the picker is a window of its own, so it reads the key
// itself. F2 renames, as on a timeline track.
bool ModMatrixPicker::handleRowKey(const juce::KeyPress& key) {
    const bool menuKey = key == juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0);
    const bool renameKey = key == juce::KeyPress(juce::KeyPress::F2Key);
    if ((!menuKey && !renameKey) || visibleItems_.empty())
        return false;
    const int entryIndex = visibleItems_[(size_t)juce::jlimit(0, (int)visibleItems_.size() - 1, highlighted_)];
    const auto& entry = entries_[(size_t)entryIndex];
    const auto& item = items_[(size_t)entry.item];
    if (!item.enabled)
        return false;
    if (renameKey) {
        if (!onRowRename)
            return false;
        onRowRename(item.id);
        return true;
    }
    if (!onRowMenu)
        return false;
    const auto area =
        rowColumn_.localAreaToGlobal(juce::Rectangle<int>(0, entry.y, rowColumn_.getWidth(), entry.height));
    onRowMenu(item.id, area);
    return true;
}

bool ModMatrixPicker::beginRowEdit(int id, const juce::String& text,
                                   std::function<void(const juce::String&)> onCommit) {
    finishRowEdit(false);
    for (const int entryIndex : visibleItems_) {
        const auto& entry = entries_[(size_t)entryIndex];
        if (items_[(size_t)entry.item].id != id)
            continue;
        const auto view = viewport_.getViewArea();
        if (entry.y < view.getY() || entry.y + entry.height > view.getBottom())
            viewport_.setViewPosition(0, entry.y);

        const auto& colours = synth::theme::themeOf(*this).colors;
        auto editor = std::make_unique<juce::TextEditor>("rowEditor");
        editor->setComponentID("aiHistoryRename");
        editor->setTitle("Conversation name");
        editor->setTooltip("Type a name. Return saves it, Escape keeps the old one.");
        editor->setFont(juce::Font{juce::FontOptions(kEditorFontSize)});
        editor->setColour(juce::TextEditor::backgroundColourId, colours.surfaceHi);
        editor->setColour(juce::TextEditor::textColourId, colours.textPrimary);
        editor->setColour(juce::TextEditor::highlightColourId, colours.accent.withAlpha(0.35f));
        editor->setColour(juce::TextEditor::highlightedTextColourId, colours.textPrimary);
        editor->setColour(juce::TextEditor::outlineColourId, colours.accent);
        editor->setColour(juce::TextEditor::focusedOutlineColourId, colours.accent);
        editor->setSelectAllWhenFocused(true);
        editor->setText(text, juce::dontSendNotification);
        editor->setBounds(kEditorInset, entry.y + (entry.height - kEditorHeight) / 2,
                          juce::jmax(40, rowColumn_.getWidth() - 2 * kEditorInset), kEditorHeight);

        // The field is deleted by the picker, never from inside its own callback: the end waits for the next turn.
        juce::Component::SafePointer<ModMatrixPicker> safe(this);
        editor->onReturnKey = [safe] {
            juce::MessageManager::callAsync([safe] {
                if (auto* self = safe.getComponent())
                    self->finishRowEdit(true);
            });
        };
        editor->onEscapeKey = [safe] {
            juce::MessageManager::callAsync([safe] {
                if (auto* self = safe.getComponent())
                    self->finishRowEdit(false);
            });
        };
        editor->onFocusLost = editor->onEscapeKey;

        rowEditCommit_ = std::move(onCommit);
        rowColumn_.addChildComponent(*editor);
        rowEditFade_ = std::make_unique<FadeVisibility>(std::vector<juce::Component*>{editor.get()});
        rowEditor_ = std::move(editor);
        rowEditFade_->setShown(true);
        rowEditor_->grabKeyboardFocus();
        return true;
    }
    return false;
}

// Ends the rename: a commit hands the trimmed text on once; either way the search field gets the keyboard back.
void ModMatrixPicker::finishRowEdit(bool commit) {
    if (rowEditor_ == nullptr)
        return;
    const auto text = rowEditor_->getText().trim();
    auto callback = std::move(rowEditCommit_);
    rowEditCommit_ = nullptr;
    rowEditor_->onReturnKey = nullptr;
    rowEditor_->onEscapeKey = nullptr;
    rowEditor_->onFocusLost = nullptr;
    rowEditFade_.reset();
    rowEditor_.reset();
    if (isShowing())
        searchEditor_->grabKeyboardFocus();
    if (commit && text.isNotEmpty() && callback)
        callback(text);
}

void ModMatrixPicker::rightClickVisibleItemForTest(int index) {
    if (index >= 0 && (size_t)index < visibleItems_.size())
        requestRowMenu(visibleItems_[(size_t)index], std::nullopt);
}

} // namespace synth::ui
