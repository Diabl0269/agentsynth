#include "EQCompareMenu.h"

#include "EQComparePopover.h"
#include "UI/Layout/PopupHost.h"

namespace synth::ui {

EQCompareMenu::EQCompareMenu()
    : slot_(std::make_unique<PopoverSlot>()) {}

EQCompareMenu::~EQCompareMenu() { close(); }

// The list leaves with its fade, not with the pop of whatever opened it.
void EQCompareMenu::close() {
    if (auto* box = slot_->box())
        box->removeKeyListener(this);
    slot_->close();
}

bool EQCompareMenu::isOpen() const { return slot_->isOpen(); }

void EQCompareMenu::toggle(juce::Component& trigger, std::shared_ptr<EQCompareModel> model) {
    PopoverOptions options;
    options.trigger = &trigger;
    options.preferAbove = opensAbove;
    // The box can outlive this by its fade, so it holds copies.
    options.findEscapeFocus = [safe = juce::Component::SafePointer<juce::Component>(&trigger),
                               fallback = fallbackFocus]() -> juce::Component* {
        if (safe != nullptr && safe->isShowing() && safe->getWantsKeyboardFocus())
            return safe.getComponent();
        return fallback ? fallback() : nullptr;
    };
    const auto result = slot_->open([model] { return std::make_unique<EQComparePopover>(model); },
                                    trigger.getScreenBounds(), nullptr, options);
    if (result != PopoverSlot::Result::Opened || slot_->content() == nullptr)
        return;
    if (slot_->box() != nullptr)
        slot_->box()->addKeyListener(this);
    juce::MessageManager::callAsync([list = juce::Component::SafePointer<juce::Component>(slot_->content())] {
        if (auto* open = dynamic_cast<EQComparePopover*>(list.getComponent()))
            open->focusFirstRow();
    });
}

bool EQCompareMenu::keyPressed(const juce::KeyPress& key, juce::Component*) { return onKey && onKey(key); }

} // namespace synth::ui
