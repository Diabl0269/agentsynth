// CurveEditorCorners.cpp -- a curve editor whose points are corners or smooth (setCornersEditable): the switch, its key
// and a point's menu. The class is declared in CurveEditorComponent.h.
#include "CurveEditorComponent.h"

#include "Modules/Shapes/FormulaNumbers.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Layout/PointEditing/PointEditorKeys.h"
#include "UI/Timeline/AutomationLanes/PointReadout/PointValueField.h"
#include <algorithm>

namespace synth::ui {

namespace {

// Places are typed and read as a formula has them: -1 to 1 across and up, the middle at 0.
constexpr int kPlaceDecimals = 3;
juce::String placeText(double share) { return synth::shapes::plainNumber(2.0 * share - 1.0, kPlaceDecimals); }

std::optional<juce::Point<double>> parsePlace(const juce::String& text) {
    const auto parts = juce::StringArray::fromTokens(text, ",; ", {});
    juce::Array<double> numbers;
    for (const auto& part : parts)
        if (part.isNotEmpty()) {
            const auto number = PointValueField::parseNumber(part);
            if (!number.has_value())
                return std::nullopt;
            numbers.add(juce::jlimit(-1.0, 1.0, *number));
        }
    if (numbers.size() != 2)
        return std::nullopt;
    return juce::Point<double>{0.5 + 0.5 * numbers[0], 0.5 + 0.5 * numbers[1]};
}

} // namespace

void CurveEditorComponent::setCornersEditable(bool editable) {
    corners_ = editable;
    repaint();
}

bool CurveEditorComponent::setSelectedSmooth(bool smooth) {
    if (readOnly_)
        return false;
    CurveModel changed = model_;
    bool any = false;
    for (const int i : selection_.selected())
        any = changed.setSmooth(i, smooth) || any;
    if (!any)
        return false;
    beginGesture();
    auto drawnBefore = drawnBeforeEdit();
    model_ = std::move(changed);
    glideLineFrom(std::move(drawnBefore), {true, -1});
    if (onPointsChanged)
        onPointsChanged();
    endGesture();
    repaint();
    juce::AccessibilityHandler::postAnnouncement(smooth ? "Smooth" : "Corner",
                                                 juce::AccessibilityHandler::AnnouncementPriority::medium);
    return true;
}

// With both kinds selected the first press makes them all smooth.
bool CurveEditorComponent::toggleCorners() {
    const auto& selected = selection_.selected();
    const bool anyCorner = std::any_of(selected.begin(), selected.end(), [this](int i) {
        return i > 0 && i < model_.getNumNodes() - 1 && !model_.getNode(i).smooth;
    });
    return setSelectedSmooth(anyCorner);
}

bool CurveEditorComponent::cornerKeyPressed(const juce::KeyPress& key) {
    if (!corners_ || key != juce::KeyPress('c'))
        return false;
    toggleCorners();
    return true;
}

juce::PopupMenu CurveEditorComponent::makePointMenu() {
    const int index = cursorIndex();
    const bool inner = index > 0 && index < model_.getNumNodes() - 1;
    const bool smooth = index >= 0 && model_.getNode(index).smooth;
    const juce::Component::SafePointer<CurveEditorComponent> safe(this);
    juce::PopupMenu menu;
    const auto add = [&](const juce::String& name, const juce::String& key, bool enabled, bool ticked,
                         std::function<void(CurveEditorComponent&)> run) {
        juce::PopupMenu::Item item(name);
        item.shortcutKeyDescription = key;
        item.isEnabled = enabled;
        item.isTicked = ticked;
        item.action = [safe, run = std::move(run)] {
            if (safe != nullptr)
                run(*safe);
        };
        if (name == "Delete")
            synth::ui::addDestructiveItem(menu, std::move(item));
        else
            menu.addItem(std::move(item));
    };
    add("Corner", "C", inner, !smooth, [](auto& editor) { editor.setSelectedSmooth(false); });
    add("Smooth", "C", inner, smooth, [](auto& editor) { editor.setSelectedSmooth(true); });
    menu.addSeparator();
    add("Type its position...", {}, index >= 0, false, [](auto& editor) { editor.typePointPosition(); });
    add("Delete", ShortcutManager::keyPressToDisplayString(juce::KeyPress(juce::KeyPress::backspaceKey)),
        index >= 0 && model_.canRemovePoint(index), false, [](auto& editor) { editor.removeSelectedNodes(); });
    return menu;
}

bool CurveEditorComponent::showPointMenu(int index, juce::Point<int> screenPosition) {
    if (readOnly_ || !corners_ || index < 0 || index >= model_.getNumNodes() || !model_.getNode(index).isMovable())
        return false;
    if (!isSelected(index))
        setSelectedIndex(index);
    makePointMenu().showMenuAsync(contextMenuOptionsAtPoint(screenPosition));
    return true;
}

bool CurveEditorComponent::showPointMenuForKeyboard() {
    if (readOnly_) {
        showReadOnlyHint();
        return true;
    }
    if (cursorIndex() < 0)
        selectNodeRelative(1);
    if (cursorIndex() < 0)
        return false;
    return showPointMenu(cursorIndex(), localPointToGlobal(currentGeometry().nodePosition(cursorIndex()).roundToInt()));
}

// The end points keep their place across; a point typed past a neighbour goes past it.
void CurveEditorComponent::typePointPosition() {
    const int index = cursorIndex();
    if (index < 0 || readOnly_)
        return;
    if (positionField_ == nullptr)
        positionField_ = std::make_unique<PointValueField>(*this);
    auto typed = std::make_shared<juce::Point<double>>();
    positionField_->parse = [typed](const juce::String& text) -> std::optional<double> {
        const auto place = parsePlace(text);
        if (!place.has_value())
            return std::nullopt;
        *typed = *place;
        return 0.0;
    };
    positionField_->onCommit = [this, typed, index](double) { movePointTo(index, *typed); };
    const auto& node = model_.getNode(index);
    positionField_->open(currentGeometry().nodePosition(index), placeText(node.x) + ", " + placeText((double)node.y),
                         "Point position, across and up, -1 to 1");
}

void CurveEditorComponent::movePointTo(int index, juce::Point<double> place) {
    if (readOnly_ || index < 0 || index >= model_.getNumNodes())
        return;
    const auto& node = model_.getNode(index);
    if (std::abs(node.x - place.x) < 1e-6 && std::abs((double)node.y - place.y) < 1e-6)
        return;
    beginGesture();
    setSelectedIndex(applyNodeTarget(index, place, true));
    endGesture();
}

} // namespace synth::ui
