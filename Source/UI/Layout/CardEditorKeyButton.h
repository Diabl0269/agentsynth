#pragma once

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/UIAnimation.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** A card's "open my editor" button: its tooltip also names the other two ways in (a double-click on the card and
 *  the "cardOpenEditor" key as bound when the tip is shown). A disabled button keeps its plain tip, which says why. */
template <class Base>
class CardEditorKeyButton : public Base {
public:
    using Base::Base;

    juce::String getTooltip() override {
        const auto tip = Base::getTooltip();
        if (tip.isEmpty() || !this->isEnabled())
            return tip;
        const auto* shortcuts = shortcutsReachableFrom(this);
        const auto key = shortcuts != nullptr ? shortcuts->getBinding("cardOpenEditor") : juce::KeyPress('e');
        return formatShortcutHint(tip + ", or double-click the card",
                                  key.isValid() ? ShortcutManager::keyPressToDisplayString(key) : juce::String());
    }
};

} // namespace synth::ui
