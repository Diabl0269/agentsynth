// Concern: the pop-up menu switch row, and the keys and tooltip its menu window needs because of it.
#include "UI/Layout/MenuSwitchRow.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/PointerState.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <optional>
#include <vector>

namespace synth::ui {

namespace {

constexpr int kEdge = 10;       // the menu item text inset drawPopupMenuItem uses
constexpr int kTickGutter = 16; // what a ticked item's text shifts by
constexpr int kNameGap = 16;
constexpr int kSwitchHitWidth = SwitchGlide::kWidth + 2 * kEdge;
constexpr float kBlockedAlpha = 0.4f;
constexpr int kRefreshHz = 10;
const juce::Identifier kMenuPartsId("menuSwitchParts");

MenuSwitchRow* rowIn(juce::Component& item) {
    for (auto* child : item.getChildren())
        if (auto* row = dynamic_cast<MenuSwitchRow*>(child))
            return row;
    return nullptr;
}

bool invoke(juce::Component& item, juce::AccessibilityActionType type) {
    auto* handler = item.getAccessibilityHandler();
    return handler != nullptr && handler->getActions().invoke(type);
}

// A menu item the keys stop on: a switch row, or a native row that can be pressed (not a header or a disabled line).
bool isStop(juce::Component& item) {
    if (rowIn(item) != nullptr)
        return true;
    auto* handler = item.getAccessibilityHandler();
    return handler != nullptr && handler->getActions().contains(juce::AccessibilityActionType::press);
}

std::vector<juce::Component*> stopsOf(juce::Component& window) {
    std::vector<juce::Component*> stops;
    for (auto* child : window.getChildren())
        if (isStop(*child))
            stops.push_back(child);
    return stops;
}

// The menu window is its own desktop window, so the app's tooltip window never sees it: this one shows tips for that
// menu only.
class MenuTooltipWindow final : public AppTooltipWindow {
public:
    explicit MenuTooltipWindow(juce::Component& menu)
        : AppTooltipWindow(nullptr)
        , menu_(&menu) {}
    juce::String getTipFor(juce::Component& c) override {
        if (isQuiet())
            return {};
        quietAt_.reset();
        return menu_ != nullptr && menu_->isParentOf(&c) ? AppTooltipWindow::getTipFor(c) : juce::String();
    }
    // A tip beside a resting pointer would cover the switch of the row the keys went to.
    void quietUntilPointerMoves() {
        quietAt_ = pointerPosition();
        hideTip();
    }
    bool isQuiet() const { return quietAt_ == pointerPosition(); } // the pointer has not moved since a key

private:
    juce::Component::SafePointer<juce::Component> menu_;
    std::optional<juce::Point<int>> quietAt_;
};

// What a menu window with switch rows carries. juce skips a row that is not triggered by a click when the arrows move,
// so the arrows are walked here over every row, and Space and Return are answered for switch rows.
class MenuParts final
    : public juce::ReferenceCountedObject
    , public juce::KeyListener
    , public juce::MouseListener {
public:
    explicit MenuParts(juce::Component& window)
        : tooltips_(window) {}

    void mouseEnter(const juce::MouseEvent& e) override { follow(e.eventComponent); }
    void mouseMove(const juce::MouseEvent& e) override { follow(e.eventComponent); }

    bool keyPressed(const juce::KeyPress& key, juce::Component* window) override {
        if (window == nullptr || key.getModifiers().isAnyModifierKeyDown())
            return false;
        const auto stops = stopsOf(*window);
        const int current = currentStop(stops);
        const bool down = key.isKeyCode(juce::KeyPress::downKey);
        if (down || key.isKeyCode(juce::KeyPress::upKey)) {
            if (stops.empty())
                return false;
            const int count = (int)stops.size();
            const int next = current < 0 ? (down ? 0 : count - 1) : (current + (down ? 1 : count - 1)) % count;
            tooltips_.quietUntilPointerMoves();
            last_ = stops[(std::size_t)next];
            return invoke(*last_, juce::AccessibilityActionType::focus);
        }
        auto* row = current >= 0 ? rowIn(*stops[(std::size_t)current]) : nullptr;
        if (row == nullptr)
            return false;
        if (key.isKeyCode(juce::KeyPress::spaceKey)) {
            tooltips_.quietUntilPointerMoves();
            if (row->hasSwitch())
                row->flipSwitch();
            else
                row->pick();
        } else if (key.isKeyCode(juce::KeyPress::returnKey))
            row->pick();
        else
            return false;
        return true;
    }

    bool areTipsQuiet() const { return tooltips_.isQuiet(); }

private:
    // The pointer highlights what it is over, so the arrows carry on from there.
    void follow(juce::Component* c) {
        while (c != nullptr && c->getParentComponent() != nullptr &&
               c->getParentComponent()->getParentComponent() != nullptr)
            c = c->getParentComponent();
        if (c != nullptr && c->getParentComponent() != nullptr)
            last_ = c;
    }

    // The highlighted stop. A switch row says so itself; juce does not say which of its own rows is highlighted (their
    // accessibility focus is on the first row before anything is), so that one is the last the arrows or pointer chose.
    int currentStop(const std::vector<juce::Component*>& stops) const {
        for (std::size_t i = 0; i < stops.size(); ++i)
            if (auto* row = rowIn(*stops[i]); row != nullptr && row->isItemHighlighted())
                return (int)i;
        for (std::size_t i = 0; i < stops.size(); ++i)
            if (stops[i] == last_.getComponent() && rowIn(*stops[i]) == nullptr)
                return (int)i;
        return -1;
    }

    juce::Component::SafePointer<juce::Component> last_;
    MenuTooltipWindow tooltips_;
};

class RowAccessibility final : public juce::AccessibilityHandler {
public:
    explicit RowAccessibility(MenuSwitchRow& row)
        : juce::AccessibilityHandler(row, juce::AccessibilityRole::menuItem, actionsFor(row))
        , row_(row) {}
    juce::String getTitle() const override { return row_.accessibleName(); }
    juce::String getHelp() const override {
        auto tip = row_.getTooltip(); // the row's own reason, where it has one
        return tip.isNotEmpty() ? tip : row_.switchTooltip();
    }
    juce::AccessibleState getCurrentState() const override {
        auto state = juce::AccessibilityHandler::getCurrentState().withSelectable();
        if (row_.hasSwitch())
            state = state.withCheckable();
        if (row_.getState().on)
            state = state.withChecked();
        return row_.isItemHighlighted() ? state.withSelected() : state;
    }

private:
    static juce::AccessibilityActions actionsFor(MenuSwitchRow& row) {
        auto actions = juce::AccessibilityActions();
        if (row.hasSwitch())
            actions.addAction(juce::AccessibilityActionType::toggle, [&row] { row.flipSwitch(); });
        return actions.addAction(juce::AccessibilityActionType::press, [&row] { row.pick(); })
            .addAction(juce::AccessibilityActionType::focus, [&row] {
                if (auto* item = row.getParentComponent())
                    invoke(*item, juce::AccessibilityActionType::focus);
            });
    }

    MenuSwitchRow& row_;
};

} // namespace

// The switch's own hit area and tooltip; the row paints the switch.
class MenuSwitchRow::SwitchCell final
    : public juce::Component
    , public juce::SettableTooltipClient
    , public synth::testmode::StateSource {
public:
    explicit SwitchCell(MenuSwitchRow& row)
        : row_(row) {
        setAccessible(false); // the row announces the switch
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (e.mods.isLeftButtonDown() && getLocalBounds().contains(e.getPosition()))
            row_.flipSwitch();
    }
    void addTestModeState(juce::DynamicObject& into) const override {
        into.setProperty("switchOn", row_.state_.on);
        into.setProperty("canFlip", row_.state_.canFlip && row_.state_.available);
    }

private:
    MenuSwitchRow& row_;
};

MenuSwitchRow::MenuSwitchRow(juce::String name, bool ticked, MenuSwitch control)
    : juce::PopupMenu::CustomComponent(false)
    , name_(std::move(name))
    , ticked_(ticked)
    , control_(std::move(control))
    , cell_(std::make_unique<SwitchCell>(*this)) {
    setComponentID("menuRow:" + name_);
    cell_->setComponentID("menuSwitch:" + name_);
    addChildComponent(*cell_);
    cell_->setVisible(control_.showSwitch);
    if (control_.read)
        state_ = control_.read();
    showState(false);
}

MenuSwitchRow::~MenuSwitchRow() { stopTimer(); }

void MenuSwitchRow::getIdealSize(int& width, int& height) {
    getLookAndFeel().getIdealPopupMenuItemSize(name_, false, 0, width, height);
    // The size drawPopupMenuItem draws the name at.
    const auto font = juce::Font(juce::FontOptions(synth::theme::themeOf(*this).type.label + 2.5f));
    width = kEdge + kTickGutter + juce::roundToInt(juce::GlyphArrangement::getStringWidth(font, name_)) + kEdge;
    if (control_.showSwitch)
        width += kNameGap + SwitchGlide::kWidth;
}

void MenuSwitchRow::paint(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    const auto name = c.textMuted.interpolatedWith(c.textPrimary, glide_.amount());
    // juce insets a custom row by the menu's border; painting over it lines the name and highlight up with native rows.
    const auto row = getLocalBounds().expanded(getLookAndFeel().getPopupMenuBorderSize(), 0);
    getLookAndFeel().drawPopupMenuItem(g, row, false, true, isItemHighlighted(), ticked_, false, name_, {}, nullptr,
                                       &name);
    if (!control_.showSwitch)
        return;
    const auto pill = getLocalBounds()
                          .reduced(kEdge, 0)
                          .removeFromRight(SwitchGlide::kWidth)
                          .withSizeKeepingCentre(SwitchGlide::kWidth, SwitchGlide::kHeight)
                          .toFloat();
    const bool blocked = !state_.available || !state_.canFlip;
    if (blocked)
        g.beginTransparencyLayer(kBlockedAlpha);
    glide_.paint(g, pill, {c.accent, c.textMuted, c.bg0});
    if (blocked)
        g.endTransparencyLayer();
}

void MenuSwitchRow::resized() { cell_->setBounds(getLocalBounds().removeFromRight(kSwitchHitWidth)); }

void MenuSwitchRow::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isLeftButtonDown() && getLocalBounds().contains(e.getPosition()))
        pick();
}

void MenuSwitchRow::parentHierarchyChanged() {
    auto* item = getParentComponent();
    auto* window = item != nullptr ? item->getParentComponent() : nullptr;
    if (window == nullptr) {
        stopTimer();
        return;
    }
    if (!window->getProperties().contains(kMenuPartsId)) {
        auto* parts = new MenuParts(*window);
        window->getProperties().set(kMenuPartsId, juce::var(parts));
        window->addKeyListener(parts);
        window->addMouseListener(parts, true);
    }
    startTimerHz(kRefreshHz);
}

std::unique_ptr<juce::AccessibilityHandler> MenuSwitchRow::createAccessibilityHandler() {
    return std::make_unique<RowAccessibility>(*this);
}

void MenuSwitchRow::flipSwitch() {
    refresh();
    if (!control_.showSwitch || !state_.available || !state_.canFlip || !control_.flip)
        return;
    juce::Component::SafePointer<MenuSwitchRow> safeThis(this);
    control_.flip(!state_.on); // restarts the device; the row shows whatever came of it
    if (safeThis == nullptr)
        return;
    auto* item = getParentComponent();
    auto* window = item != nullptr ? item->getParentComponent() : nullptr;
    if (window == nullptr) {
        refresh();
        return;
    }
    for (auto* child : window->getChildren())
        if (auto* row = rowIn(*child))
            row->refresh();
}

void MenuSwitchRow::pick() {
    refresh();
    if (state_.available && state_.pickable)
        triggerMenuItem();
}

void MenuSwitchRow::refresh() {
    if (!control_.read)
        return;
    const auto next = control_.read();
    const bool changed = next.on != state_.on || next.canFlip != state_.canFlip || next.available != state_.available ||
                         next.pickable != state_.pickable;
    if (!changed)
        return;
    state_ = next;
    showState(true);
    repaint();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
}

// The glide carries the switch, or an action row's own muted-to-full name.
void MenuSwitchRow::showState(bool animate) {
    if (control_.showSwitch) {
        cell_->setTooltip(switchTooltip());
        setTooltip(ticked_ && state_.available && !state_.on ? control_.offPickedTip : juce::String());
        glide_.retarget(state_.on, animate);
    } else {
        setTooltip(state_.available && !state_.pickable ? control_.blockedTip : juce::String());
        glide_.retarget(state_.pickable, animate);
    }
}

juce::String MenuSwitchRow::accessibleName() const {
    if (!control_.showSwitch)
        return state_.available && !state_.pickable ? name_ + ", " + control_.blockedTip : name_;
    return name_ + (state_.on ? ", on" : ", off") + (ticked_ ? ", selected" : "");
}

juce::String MenuSwitchRow::switchTooltip() const {
    return state_.available && !state_.canFlip ? control_.blockedTip : control_.tooltip;
}

juce::Component& MenuSwitchRow::getSwitchForTest() noexcept { return *cell_; }

bool areMenuTipsQuietForTest(juce::Component& menuWindow) {
    const auto held = menuWindow.getProperties()[kMenuPartsId];
    const auto* parts = dynamic_cast<MenuParts*>(held.getObject());
    return parts != nullptr && parts->areTipsQuiet();
}

void addMenuSwitchRow(juce::PopupMenu& menu, int itemId, const juce::String& name, bool ticked, MenuSwitch control,
                      std::function<void()> action) {
    jassert(itemId != 0);
    juce::PopupMenu::Item item;
    item.itemID = itemId;
    item.text = name;
    item.isTicked = ticked;
    item.customComponent = new MenuSwitchRow(name, ticked, std::move(control));
    item.action = std::move(action);
    menu.addItem(std::move(item));
}

} // namespace synth::ui
