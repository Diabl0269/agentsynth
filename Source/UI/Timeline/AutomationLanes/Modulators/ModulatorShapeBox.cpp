// Concern: the modulator row's Shape button -- its chip, its picture, and the menu that names every shape beside its
// picture.
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorShapeBox.h"

#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr float kChipRadius = 5.0f; // the corner of the control chips beside it
constexpr int kShapeCount = 6;

constexpr int kRowHeight = 24;
constexpr int kRowPadding = 10;
constexpr int kRowGap = 8;
constexpr int kPictureWidth = 24;

juce::String menuName(int shapeIndex) {
    return shapeIndex == 4 ? juce::String("S&H") : ModulatorShapeIcon::nameForShape(shapeIndex);
}

juce::Font rowFont(const juce::Component& c) {
    return juce::Font(juce::FontOptions(synth::theme::themeOf(c).type.label + 2.0f));
}

/** One menu row: the shape's picture and its name, both in the accent on the current shape. */
class ShapeMenuRow : public juce::PopupMenu::CustomComponent {
public:
    ShapeMenuRow(int shapeIndex, bool current)
        : juce::PopupMenu::CustomComponent(true)
        , shape_(shapeIndex)
        , current_(current) {
        setInterceptsMouseClicks(false, false); // the menu item announces and picks the row
    }

    void getIdealSize(int& width, int& height) override {
        width = 2 * kRowPadding + kPictureWidth + kRowGap +
                juce::GlyphArrangement::getStringWidthInt(rowFont(*this), menuName(shape_)) + 1;
        height = kRowHeight;
    }

    void paint(juce::Graphics& g) override {
        const auto& c = synth::theme::themeOf(*this).colors;
        if (isItemHighlighted()) {
            g.setColour(c.accent.withAlpha(0.18f));
            g.fillRect(getLocalBounds());
        }
        const auto ink = current_ ? c.accent : c.textPrimary;
        auto area = getLocalBounds().reduced(kRowPadding, 0);
        ModulatorShapeIcon::paintShape(
            g, shape_, area.removeFromLeft(kPictureWidth).toFloat().withSizeKeepingCentre(kPictureWidth, 17), ink);
        area.removeFromLeft(kRowGap);
        g.setColour(ink);
        g.setFont(rowFont(*this));
        g.drawText(menuName(shape_), area, juce::Justification::centredLeft, false);
    }

private:
    int shape_;
    bool current_;
};
} // namespace

ModulatorShapeBox::ModulatorShapeBox() {
    icon_.setInterceptsMouseClicks(false, false);
    icon_.setAccessible(false); // the button itself says which shape it shows
    addAndMakeVisible(icon_);
    refreshMenu();
}

void ModulatorShapeBox::refreshMenu() {
    const int current = getSelectedId(); // read first: a combo with an empty menu has no selection
    auto& menu = *getRootMenu();
    menu.clear();
    for (int i = 0; i < kShapeCount; ++i) {
        juce::PopupMenu::Item item(menuName(i));
        item.itemID = i + 1;
        item.isTicked = current == i + 1;
        item.customComponent = new ShapeMenuRow(i, item.isTicked);
        menu.addItem(std::move(item));
    }
}

juce::PopupMenu::Options ModulatorShapeBox::menuOptions() {
    return juce::PopupMenu::Options()
        .withTargetComponent(this)
        .withInitiallySelectedItem(getSelectedId())
        .withMinimumWidth(getWidth())
        .withMaximumNumColumns(1);
}

void ModulatorShapeBox::showPopup() {
    if (!isEnabled())
        return;
    refreshMenu();
    getRootMenu()->setLookAndFeel(&getLookAndFeel());
    getRootMenu()->showMenuAsync(menuOptions(), [self = SafePointer<ModulatorShapeBox>(this)](int picked) {
        if (self == nullptr)
            return;
        self->hidePopup(); // lowers the combo's own "menu is open" latch
        if (picked != 0)
            self->setSelectedId(picked);
    });
}

void ModulatorShapeBox::mouseDown(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu())
        juce::ComboBox::mouseDown(e);
    else if (onContextMenu)
        onContextMenu(e.getScreenPosition());
}

// The border follows the pointer.
void ModulatorShapeBox::mouseEnter(const juce::MouseEvent&) { repaint(); }
void ModulatorShapeBox::mouseExit(const juce::MouseEvent&) { repaint(); }

void ModulatorShapeBox::setControlName(const juce::String& name) {
    controlName_ = name;
    setTitle(name);
    refreshPicture();
}

void ModulatorShapeBox::showShape(int shapeIndex) {
    setSelectedId(shapeIndex + 1, juce::dontSendNotification);
    refreshPicture();
}

void ModulatorShapeBox::refreshPicture() {
    const int shape = getSelectedId() - 1;
    icon_.setShape(shape);
    setTooltip(controlName_ + ": " + ModulatorShapeIcon::nameForShape(shape));
}

// The combo's own text label is given no room: the name shows in the menu and the tooltip only.
void ModulatorShapeBox::resized() {
    for (auto* child : getChildren())
        if (child != &icon_)
            child->setBounds({});
    icon_.setBounds(getLocalBounds().withSizeKeepingCentre(26, 15));
}

void ModulatorShapeBox::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto chip = getLocalBounds().toFloat().reduced(0.5f);
    const bool hot = isEnabled() && (isMouseOver(true) || isPopupActive());
    g.setColour(theme.colors.bg1);
    g.fillRoundedRectangle(chip, kChipRadius);
    paintSideMenuNotch(g, chip, kChipRadius, {1.0f, 1.0f}, sideMenuNotchInk(theme), isEnabled(),
                       theme.metrics.borderWidth * 0.5f);
    g.setColour(hot ? theme.colors.accent : theme.colors.border);
    g.drawRoundedRectangle(chip, kChipRadius, theme.metrics.borderWidth);
}

void ModulatorShapeBox::paintOverChildren(juce::Graphics& g) {
    synth::ui::paintFocusRing(g, getLocalBounds().toFloat(), *this, kChipRadius);
}

} // namespace synth::ui
