#include "WavetableTableBox.h"
#include "Modules/WavetableOscillatorModule/WavetableOscillatorModule.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeIcons.h"

namespace synth::ui {

namespace {
constexpr int kDrawItemId = 1000; // clear of the choices, which are numbered from 1
}

juce::PopupMenu WavetableTableBox::popupMenuForShowing() {
    juce::PopupMenu menu;
    for (int i = 0; i < getNumItems(); ++i)
        menu.addItem(getItemId(i), getItemText(i), true, getItemId(i) == getSelectedId());
    menu.addSeparator();
    menu.addItem(drawYourOwnItem(kDrawItemId, synth::theme::themeOf(*this).colors.textPrimary));
    return menu;
}

void WavetableTableBox::showPopup() {
    auto options = juce::PopupMenu::Options()
                       .withTargetComponent(this)
                       .withItemThatMustBeVisible(getSelectedId())
                       .withInitiallySelectedItem(getSelectedId())
                       .withMinimumWidth(getWidth())
                       .withMaximumNumColumns(1)
                       .withStandardItemHeight(juce::jmax(0, getHeight() - 2));
    popupMenuForShowing().showMenuAsync(options, [self = SafePointer<WavetableTableBox>(this)](int picked) {
        if (self == nullptr)
            return;
        self->hidePopup(); // lowers the combo's own "menu is open" latch
        if (picked == kDrawItemId)
            self->openFormulaBox();
        else if (picked > 0)
            self->setSelectedId(picked);
    });
}

void WavetableTableBox::openFormulaBox() {
    auto* opener = pencil_ != nullptr ? pencil_.getComponent() : this;
    if (formulaSetup)
        formula_.open(formulaSetup(), *opener, opener);
}

// The label is set only by a selection, so the selection is made again for the new name to show. It is read before the
// rename: a combo whose label no longer matches its item reports nothing selected.
void WavetableTableBox::setLoadedName(const juce::String& name) {
    const int id = WavetableOscillatorModule::kLoadedTableChoice + 1;
    if (getItemText(indexOfItemId(id)) == name)
        return;
    const bool selected = getSelectedId() == id;
    changeItemText(id, name);
    if (selected)
        setSelectedId(id, juce::dontSendNotification);
}

} // namespace synth::ui
