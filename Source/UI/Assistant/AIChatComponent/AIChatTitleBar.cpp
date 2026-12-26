#include "UI/Assistant/AIChatComponent/AIChatTitleBar.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/RingStep.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <BinaryData.h>

namespace synth {

namespace {

constexpr float kNameFontHeight = 13.5f;
constexpr int kEdgeInset = 4;
constexpr int kLogoNameGap = 6;

// The factory keys, for the tooltips of a bar that has no manager (a panel on its own, a test).
const ShortcutManager& factoryShortcuts() {
    static const ShortcutManager defaults;
    return defaults;
}

// The transparent mark at the size that is sharp on this display: 32 px at 1x, 64 at 2x, 128 and 256 above that.
juce::Image logoFor(float pixelScale) {
    struct Source {
        const char* data;
        int size;
        float maxScale;
    };
    const Source sources[] = {
        {BinaryData::agentsynthlogotransparent32_png, BinaryData::agentsynthlogotransparent32_pngSize, 1.0f},
        {BinaryData::agentsynthlogotransparent64_png, BinaryData::agentsynthlogotransparent64_pngSize, 2.0f},
        {BinaryData::agentsynthlogotransparent128_png, BinaryData::agentsynthlogotransparent128_pngSize, 4.0f},
        {BinaryData::agentsynthlogotransparent256_png, BinaryData::agentsynthlogotransparent256_pngSize, 1.0e9f}};
    for (const auto& source : sources)
        if (pixelScale <= source.maxScale)
            return juce::ImageCache::getFromMemory(source.data, source.size);
    return {};
}

void setUpButton(synth::ui::IconButton& button, const juce::String& name, const juce::String& id) {
    button.setTitle(name);
    button.setComponentID(id);
    button.setWantsKeyboardFocus(true);
}

} // namespace

struct AIChatTitleBar::ShortcutRef {
    juce::WeakReference<ShortcutManager> ref;
};

ShortcutManager* AIChatTitleBar::shortcuts() const {
    return shortcutsRef_ != nullptr ? shortcutsRef_->ref.get() : nullptr;
}

AIChatTitleBar::AIChatTitleBar()
    : newChat_("New chat", synth::theme::Glyph::Plus)
    , history_("History", synth::theme::Glyph::Clock)
    , knowledge_("Knowledge", synth::theme::Glyph::Knowledge)
    , export_("Export chat", synth::theme::Glyph::Export) {
    setComponentID("aiTitleBar");
    setUpButton(newChat_, "New chat", "aiNewChatButton");
    setUpButton(history_, "History", "aiHistoryButton");
    setUpButton(knowledge_, "Knowledge", "aiKnowledgeButton");
    setUpButton(export_, "Export chat", "aiExportButton");
    knowledge_.setClickingTogglesState(false);
    knowledge_.onClick = [this] {
        if (onKnowledge)
            onKnowledge();
    };
    history_.setClickingTogglesState(false); // lit only while the list is open, set by its owner
    newChat_.onClick = [this] {
        if (onNewChat)
            onNewChat();
    };
    history_.onClick = [this] {
        if (onHistory)
            onHistory();
    };
    export_.onClick = [this] {
        if (onExport)
            onExport();
    };
    addChildComponent(usage_); // the usage widget shows itself once the account says something
    usage_.onLayoutChange = [this] { placeUsage(); };
    for (auto* button : std::initializer_list<synth::ui::IconButton*>{&newChat_, &history_, &knowledge_, &export_})
        addAndMakeVisible(*button);
    // Tab runs left to right: the widget, then the buttons. The traverser sorts by top edge, and the 24 px widget sits
    // lower than the icon buttons, so the order is set outright rather than left to the positions.
    usage_.setExplicitFocusOrder(1);
    newChat_.setExplicitFocusOrder(2);
    history_.setExplicitFocusOrder(3);
    knowledge_.setExplicitFocusOrder(4);
    export_.setExplicitFocusOrder(5);
    refreshTooltips();
}

AIChatTitleBar::~AIChatTitleBar() { setShortcutManager(nullptr); }

void AIChatTitleBar::setShortcutManager(ShortcutManager* shortcuts) {
    if (this->shortcuts() == shortcuts)
        return;
    if (auto* old = this->shortcuts())
        old->removeChangeListener(this);
    if (shortcutsRef_ == nullptr)
        shortcutsRef_ = std::make_unique<ShortcutRef>();
    shortcutsRef_->ref = shortcuts;
    if (shortcuts != nullptr)
        shortcuts->addChangeListener(this);
    refreshTooltips();
}

juce::String AIChatTitleBar::keyText(const char* actionId) const {
    const auto* live = shortcuts();
    const auto& manager = live != nullptr ? *live : factoryShortcuts();
    return shortcutHintFor(&manager, actionId, juce::KeyPress());
}

void AIChatTitleBar::refreshTooltips() {
    // The pane's tooltips use one space before the key (a pane-wide plain-words rule); the shared helper puts two.
    const auto hint = [this](const char* name, const char* actionId) {
        return synth::ui::formatShortcutHint(name, keyText(actionId)).replace("  (", " (");
    };
    newChat_.setTooltip(hint("New chat", kNewChatAction));
    const auto historyTip = hint("History", kHistoryAction);
    history_.setTooltip(historyNote_.isEmpty() ? historyTip : historyTip + ". " + historyNote_);
    knowledge_.setTooltip("Knowledge: short notes the assistant reads with each request");
    const auto exportTip = hint("Export chat", kExportAction);
    export_.setTooltip(exportEnabled_ ? exportTip : exportTip + ": nothing to export yet, send a message first");
    if (onKeysChanged)
        onKeysChanged();
}

void AIChatTitleBar::setHistoryLit(bool lit) {
    if (history_.getToggleState() != lit)
        history_.setToggleState(lit, juce::dontSendNotification);
}

void AIChatTitleBar::setExportEnabled(bool enabled) {
    exportEnabled_ = enabled;
    export_.setEnabled(enabled);
    refreshTooltips();
}

void AIChatTitleBar::setHistoryNote(const juce::String& note) {
    historyNote_ = note;
    refreshTooltips();
}

bool AIChatTitleBar::keyMatches(const char* actionId, const juce::KeyPress& key) const {
    const auto* live = shortcuts();
    const auto& manager = live != nullptr ? *live : factoryShortcuts();
    return ShortcutManager::keyPressMatches(manager.getBinding(actionId), key);
}

bool AIChatTitleBar::handleShortcut(const juce::KeyPress& key) {
    const auto* live = shortcuts();
    const auto& manager = live != nullptr ? *live : factoryShortcuts();
    const struct {
        const char* action;
        synth::ui::IconButton* button;
    } rows[] = {{kNewChatAction, &newChat_}, {kHistoryAction, &history_}, {kExportAction, &export_}};
    for (const auto& row : rows) {
        if (!ShortcutManager::keyPressMatches(manager.getBinding(row.action), key))
            continue;
        if (row.button->isEnabled() && row.button->onClick)
            row.button->onClick();
        return true; // a greyed button still owns its key: the press does nothing, and nothing else reads it
    }
    if (ShortcutManager::keyPressMatches(manager.getBinding(kAskSelectionAction), key)) {
        if (onAskAboutSelection)
            onAskAboutSelection();
        return true;
    }
    if (ShortcutManager::keyPressMatches(manager.getBinding(kPointAction), key)) {
        if (onPoint)
            onPoint();
        return true;
    }
    return false;
}

void AIChatTitleBar::resized() {
    auto bar = getLocalBounds().reduced(kEdgeInset, 0);
    // Right: the icons, Export last. Left: the mark and the name. Between: the slot the usage widget takes.
    auto icons = bar.removeFromRight(kButtonSize * 4 + kGap * 3);
    const auto at = [&](int index) {
        return juce::Rectangle<int>(icons.getX() + index * (kButtonSize + kGap), 0, kButtonSize, kButtonSize)
            .withCentre({icons.getX() + index * (kButtonSize + kGap) + kButtonSize / 2, getHeight() / 2});
    };
    newChat_.setBounds(at(0));
    history_.setBounds(at(1));
    knowledge_.setBounds(at(2));
    export_.setBounds(at(3));

    logoArea_ = bar.removeFromLeft(kLogoSize).withSizeKeepingCentre(kLogoSize, kLogoSize);
    bar.removeFromLeft(kLogoNameGap);
    const auto font = synth::theme::AppLookAndFeel::uiSemiBoldFont(kNameFontHeight);
    const int nameWidth = juce::jmin(bar.getWidth(), juce::GlyphArrangement::getStringWidthInt(font, "Synthy") + 2);
    nameArea_ = bar.removeFromLeft(nameWidth);
    bar.removeFromLeft(kLogoNameGap);
    bar.removeFromRight(kLogoNameGap);
    usageSlot_ = bar;
    placeUsage();
}

// The widget sits at the right end of its slot, next to New chat, as wide as it wants now (pie, pill, or between while
// it cross-fades) and never wider than the slot; a pill squeezes to fit a short slot and gives way below its minimum.
void AIChatTitleBar::placeUsage() {
    int width = juce::jmax(0, juce::jmin(usage_.preferredWidth(), usageSlot_.getWidth()));
    if (width < usage_.minimumWidth())
        width = 0; // too little room for the pill whole: none of it, never a cut word
    usage_.setBounds(juce::Rectangle<int>(width, UsageWidget::kHeight)
                         .withPosition(usageSlot_.getRight() - width, (getHeight() - UsageWidget::kHeight) / 2));
}

void AIChatTitleBar::paint(juce::Graphics& g) {
    const auto& colours = synth::theme::themeOf(*this).colors;
    const float pixelScale = (float)g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto logo = logoFor(pixelScale);
    if (logo.isValid()) {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(logo, logoArea_.toFloat());
    }
    g.setColour(colours.textPrimary);
    g.setFont(synth::theme::AppLookAndFeel::uiSemiBoldFont(kNameFontHeight));
    g.drawText("Synthy", nameArea_, juce::Justification::centredLeft, false);
}

bool AIChatTitleBar::moveFocusAcross(int direction) {
    std::vector<juce::Component*> stops;
    if (usage_.isVisible())
        stops.push_back(&usage_);
    for (auto* button : std::initializer_list<synth::ui::IconButton*>{&newChat_, &history_, &knowledge_, &export_})
        if (button->isEnabled())
            stops.push_back(button);
    const auto* focused = juce::Component::getCurrentlyFocusedComponent();
    for (size_t i = 0; i < stops.size(); ++i) {
        if (stops[i] != focused)
            continue;
        const int next = synth::ui::ringStep((int)stops.size(), (int)i, direction, [](int) { return true; });
        stops[(size_t)next]->grabKeyboardFocus(); // the only one in use keeps the keys
        return true;
    }
    return false;
}

bool AIChatTitleBar::keyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    if (key.isKeyCode(juce::KeyPress::leftKey))
        return moveFocusAcross(-1);
    if (key.isKeyCode(juce::KeyPress::rightKey))
        return moveFocusAcross(+1);
    return false;
}

} // namespace synth
