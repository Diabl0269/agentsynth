// AllEqsHostStep.cpp -- the ways to an EQ that name no EQ: a channel's (the All EQs button and command) and the
// previous or next one in the list (the step keys).
#include "AllEqsHost.h"
#include "AllEqsWindow.h"
#include "EqDirectory.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"

namespace synth::ui {

void AllEqsHost::showForChannel(const juce::String& stripUuid, juce::Component* opener) {
    const auto rows = directory();
    juce::String eq;
    if (stripUuid.isNotEmpty())
        for (const auto& row : rows.rows)
            if (row.strip == stripUuid && !row.eqs.empty()) {
                eq = row.eqs.front();
                break;
            }
    if (const auto all = rows.eqs(); eq.isEmpty() && !all.empty())
        eq = all.front();
    auto* window = getWindow();
    if (window == nullptr) {
        close(); // one still fading out
        ticks_->clear();
        open(findEq(eq), opener);
    } else if (eq.isNotEmpty())
        showEq(eq);
    else
        window->toFront(true);
}

// From the EQ a switch is still on its way to, so two quick presses move two.
bool AllEqsHost::stepEq(int delta) {
    if (getWindow() == nullptr)
        return false;
    const auto from = isUpdatePending() ? pending_ : getEditedEq();
    if (const auto next = directory().step(from, delta); next.isNotEmpty())
        editEq(next);
    return true;
}

bool AllEqsHost::stepKey(const juce::KeyPress& key) {
    const auto* shortcuts = keys_.getShortcutManager();
    for (const auto& [id, delta, fallback] :
         {std::tuple{"allEqsPrevious", -1, '['}, std::tuple{"allEqsNext", 1, ']'}}) {
        const auto binding = shortcuts != nullptr ? shortcuts->getBinding(id)
                                                  : juce::KeyPress(fallback, juce::ModifierKeys::commandModifier, 0);
        if (binding.isValid() && ShortcutManager::keyPressMatches(binding, key))
            return stepEq(delta);
    }
    return false;
}

} // namespace synth::ui
