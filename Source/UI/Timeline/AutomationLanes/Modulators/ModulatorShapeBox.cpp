// Concern: the modulator row's Shape button -- its chip, its picture, and the menu that names every shape beside its
// picture.
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorShapeBox.h"
#include "UI/Theme/ControlEdge.h"

#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeIcons.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/SmoothRow.h"

namespace synth::ui {

namespace {
constexpr float kChipRadius = 5.0f; // the corner of the control chips beside it
constexpr int kShapeCount = 6;
constexpr int kSampleAndHold = 4;
constexpr int kSmoothItemId = 100; // never picked: the row is not triggered by a click
constexpr int kDrawItemId = 101;
constexpr int kDrawRow = kShapeCount; // the "Draw your own..." row, beside the shapes' own indices
constexpr int kSmoothRowWidth = 190;
const juce::Identifier kSmoothKeyedId("smoothKeyed");

constexpr int kRowHeight = 24;
constexpr int kRowPadding = 10;
constexpr int kRowGap = 8;
constexpr int kPictureWidth = 24;

juce::String menuName(int shapeIndex) {
    if (shapeIndex == kDrawRow)
        return kDrawYourOwn;
    return shapeIndex == 4 ? juce::String("S&H") : ModulatorShapeIcon::nameForShape(shapeIndex);
}

juce::Font rowFont(const juce::Component& c) {
    return juce::Font(juce::FontOptions(synth::theme::themeOf(c).type.label + 2.0f));
}

/** One menu row: the shape's picture (kDrawRow: a pencil) and its name, both in the accent on the current shape. */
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
        if (isItemHighlighted() && !menuKeysAreOnSmooth()) {
            g.setColour(c.accent.withAlpha(0.18f));
            g.fillRect(getLocalBounds());
        }
        const auto ink = current_ ? c.accent : c.textPrimary;
        auto area = getLocalBounds().reduced(kRowPadding, 0);
        const auto picture = area.removeFromLeft(kPictureWidth).toFloat().withSizeKeepingCentre(kPictureWidth, 17);
        if (shape_ == kDrawRow)
            paintDrawShapeIcon(g, DrawShape::Free, picture, ink);
        else
            ModulatorShapeIcon::paintShape(g, shape_, picture, ink);
        area.removeFromLeft(kRowGap);
        g.setColour(ink);
        g.setFont(rowFont(*this));
        g.drawText(menuName(shape_), area, juce::Justification::centredLeft, false);
    }

    int getShape() const noexcept { return shape_; }

private:
    // The menu window holds the flag while the arrows are on the Smooth row.
    bool menuKeysAreOnSmooth() const {
        const auto* item = getParentComponent();
        const auto* window = item != nullptr ? item->getParentComponent() : nullptr;
        return window != nullptr && static_cast<bool>(window->getProperties()[kSmoothKeyedId]);
    }

    int shape_;
    bool current_;
};

/** The Smooth row inside the menu. A pop-up menu's arrows skip a row that no click triggers, and its keys go to the
 *  menu window, so this listens there: Down from the last shape comes here, Left/Right step the bar, Up goes back. */
class SmoothMenuRow
    : public juce::PopupMenu::CustomComponent
    , public juce::KeyListener {
public:
    using juce::Component::keyPressed;

    explicit SmoothMenuRow(std::unique_ptr<SmoothRow> row)
        : juce::PopupMenu::CustomComponent(false)
        , row_(std::move(row)) {
        addAndMakeVisible(*row_);
    }

    ~SmoothMenuRow() override { detach(); }

    void getIdealSize(int& width, int& height) override {
        width = kSmoothRowWidth;
        height = SmoothRow::kHeight;
    }
    void resized() override { row_->setBounds(getLocalBounds()); }

    void parentHierarchyChanged() override {
        auto* item = getParentComponent();
        auto* window = item != nullptr ? item->getParentComponent() : nullptr;
        if (window == window_.getComponent())
            return;
        detach();
        window_ = window;
        if (window != nullptr) {
            window->addKeyListener(this);
            window->addMouseListener(this, true);
        }
    }

    // The pointer takes over from the keys.
    void mouseMove(const juce::MouseEvent&) override { setKeyed(false); }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
        if (!row_->isKeyed()) {
            if (key != juce::KeyPress(juce::KeyPress::downKey) || !lastShapeHighlighted())
                return false;
            setKeyed(true);
            return true;
        }
        if (row_->nudge(key))
            return true;
        if (key == juce::KeyPress(juce::KeyPress::upKey)) {
            setKeyed(false);
            return true;
        }
        if (key == juce::KeyPress(juce::KeyPress::returnKey) || key == juce::KeyPress(juce::KeyPress::spaceKey)) {
            // Keeps the shape: left to the menu, the key would pick the row still highlighted behind the bar.
            if (window_ != nullptr)
                PopupMotion::dismiss(*window_, [] { juce::PopupMenu::dismissAllActiveMenus(); });
            return true;
        }
        if (key != juce::KeyPress(juce::KeyPress::escapeKey))
            setKeyed(false);
        return false;
    }

private:
    bool lastShapeHighlighted() const {
        if (window_ == nullptr)
            return false;
        for (auto* item : window_->getChildren())
            for (auto* child : item->getChildren())
                if (auto* shape = dynamic_cast<ShapeMenuRow*>(child))
                    if (shape->getShape() == kShapeCount - 1 && shape->isItemHighlighted())
                        return true;
        return false;
    }

    void setKeyed(bool keyed) {
        if (row_->isKeyed() == keyed)
            return;
        row_->setKeyed(keyed);
        if (window_ != nullptr) {
            window_->getProperties().set(kSmoothKeyedId, keyed);
            window_->repaint();
        }
    }

    void detach() {
        if (window_ == nullptr)
            return;
        window_->removeKeyListener(this);
        window_->removeMouseListener(this);
        window_->getProperties().remove(kSmoothKeyedId);
        window_ = nullptr;
    }

    std::unique_ptr<SmoothRow> row_;
    juce::Component::SafePointer<juce::Component> window_;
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

juce::PopupMenu ModulatorShapeBox::popupMenuForShowing() {
    juce::PopupMenu menu(*getRootMenu());
    if (getSelectedId() - 1 == kSampleAndHold && readSmooth != nullptr)
        addSmoothRow(menu);
    if (onDraw) {
        juce::PopupMenu::Item item(menuName(kDrawRow));
        item.itemID = kDrawItemId;
        item.customComponent = new ShapeMenuRow(kDrawRow, false);
        menu.addSeparator();
        menu.addItem(std::move(item));
    }
    return menu;
}

void ModulatorShapeBox::addSmoothRow(juce::PopupMenu& menu) {
    auto row = std::make_unique<SmoothRow>(readSmooth());
    const SafePointer<ModulatorShapeBox> self(this);
    row->onChange = [self](double value) {
        if (self != nullptr && self->onSmoothChange)
            self->onSmoothChange(value);
    };
    row->onDragStart = [self] {
        if (self != nullptr && self->onSmoothDragStart)
            self->onSmoothDragStart();
    };
    row->onDragEnd = [self] {
        if (self != nullptr && self->onSmoothDragEnd)
            self->onSmoothDragEnd();
    };
    menu.addSeparator();
    juce::PopupMenu::Item item("Smooth");
    item.itemID = kSmoothItemId;
    item.customComponent = new SmoothMenuRow(std::move(row));
    menu.addItem(std::move(item));
}

void ModulatorShapeBox::showPopup() {
    if (!isEnabled())
        return;
    refreshMenu();
    auto menu = popupMenuForShowing();
    menu.showMenuAsync(menuOptions().withTargetComponent(this),
                       [self = SafePointer<ModulatorShapeBox>(this)](int picked) {
                           if (self == nullptr)
                               return;
                           self->hidePopup(); // lowers the combo's own "menu is open" latch
                           if (picked > 0 && picked <= kShapeCount)
                               self->setSelectedId(picked);
                           else if (picked == kDrawItemId && self->onDraw)
                               self->onDraw();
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
    // Left of centre, clear of the menu notch in the lower right corner.
    icon_.setBounds(getLocalBounds().withSizeKeepingCentre(26, 15).withX(1));
}

void ModulatorShapeBox::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto chip = getLocalBounds().toFloat().reduced(0.5f);
    const bool hot = isEnabled() && (isMouseOver(true) || isPopupActive());
    g.setColour(theme.colors.bg1);
    g.fillRoundedRectangle(chip, kChipRadius);
    paintSideMenuNotch(g, chip, kChipRadius, {1.0f, 1.0f}, sideMenuNotchInk(theme), isEnabled(),
                       theme.metrics.borderWidth * 0.5f);
    g.setColour(hot ? theme.colors.accent : synth::theme::controlEdge(theme.colors, theme.colors.bg1));
    g.drawRoundedRectangle(chip, kChipRadius, theme.metrics.borderWidth);
}

void ModulatorShapeBox::paintOverChildren(juce::Graphics& g) {
    synth::ui::paintFocusRing(g, getLocalBounds().toFloat(), *this, kChipRadius);
}

} // namespace synth::ui
