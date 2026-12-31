#include "EqClashPlacesMenu.h"

#include "EqClashCount.h"
#include "UI/Layout/PopupHost.h"

namespace synth::ui {

EqClashPlacesMenu::EqClashPlacesMenu(Owner owner)
    : owner_(std::move(owner))
    , slot_(std::make_unique<PopoverSlot>()) {}

EqClashPlacesMenu::~EqClashPlacesMenu() { close(); }

void EqClashPlacesMenu::close() { slot_->close(); }

EqClashPlacesPopover* EqClashPlacesMenu::content() const {
    return dynamic_cast<EqClashPlacesPopover*>(slot_->content());
}

void EqClashPlacesMenu::toggle(EqClashCount& count, const juce::String& strip, EqClashPlacesPopover::View view) {
    PopoverOptions options;
    options.trigger = &count;
    options.preferRight = true;
    options.findEscapeFocus = [owner = owner_, strip]() -> juce::Component* {
        if (auto* back = owner.findCount(strip); back != nullptr && back->getWantsKeyboardFocus())
            return back;
        return owner.fallbackFocus();
    };
    const auto make = [&] {
        auto content = std::make_unique<EqClashPlacesPopover>(std::move(view), owner_.goTo, owner_.playheadBeat);
        content->onKey = owner_.onKey;
        content->onLeaving = [owner = owner_, strip] {
            if (auto* pressed = owner.findCount(strip))
                pressed->setOpen(false);
        };
        return content;
    };
    const auto area = count.localAreaToGlobal(count.pill());
    if (slot_->open(make, area, nullptr, options) != PopoverSlot::Result::Opened || slot_->content() == nullptr)
        return;
    strip_ = strip;
    count.setOpen(true);
    juce::MessageManager::callAsync([shown = juce::Component::SafePointer<EqClashPlacesPopover>(content())] {
        if (shown != nullptr)
            shown->focusFirstRow();
    });
}

} // namespace synth::ui
