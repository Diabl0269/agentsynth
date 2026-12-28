#include "AlertIconBounds.h"
#include "AppLookAndFeel.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::theme {

namespace {
// Room round a call-out's content for its arrow (16 px) and the shadow, which starts 4.5 px out, at the bubble's edge.
constexpr int kCallOutBorder = kPopoverShadowReach + 5;
} // namespace

// Concern: handing every popup window JUCE builds to synth::ui::PopupMotion. JUCE has no
// "window created" hook of its own, so each window kind is caught at the earliest look-and-feel
// call that receives it, before it is first shown:
//   - menus, submenus and ComboBox dropdowns: preparePopupMenuWindow, at the end of the menu
//     window's constructor;
//   - alert boxes (AlertWindow::showAsync and friends): createAlertWindow;
//   - call-out boxes: getCallOutBoxBorderSize, which the call-out's constructor asks for before
//     it puts itself on the desktop. PopupMotion::attach ignores repeats.
// Dialogs have no such call and are attached where they are launched (PopupMotion::launchDialog).

void AppLookAndFeel::preparePopupMenuWindow(juce::Component& window) {
    juce::LookAndFeel_V4::preparePopupMenuWindow(window);
    synth::ui::popup_motion::Style menuStyle;
    menuStyle.picturedAsPicked = true;
    synth::ui::PopupMotion::attach(window, std::move(menuStyle));
}

juce::AlertWindow* AppLookAndFeel::createAlertWindow(const juce::String& title, const juce::String& message,
                                                     const juce::String& button1, const juce::String& button2,
                                                     const juce::String& button3, juce::MessageBoxIconType iconType,
                                                     int numButtons, juce::Component* associatedComponent) {
    auto* alert = juce::LookAndFeel_V4::createAlertWindow(title, message, button1, button2, button3, iconType,
                                                          numButtons, associatedComponent);
    if (alert != nullptr) {
        synth::ui::makeRoomForAlertIcon(*alert, iconType);
        synth::ui::PopupMotion::attach(*alert);
    }
    return alert;
}

int AppLookAndFeel::getCallOutBoxBorderSize(const juce::CallOutBox& box) {
    // A call-out inside a parent component has no window of its own; attach() leaves it alone.
    auto& callOut = const_cast<juce::CallOutBox&>(box);
    synth::ui::PopupMotion::attach(callOut);
    markPopoverSurface(callOut);
    return kCallOutBorder;
}

// The bubble is the popover's own panel, so its rim, its arrow and the content on it are one surface.
void AppLookAndFeel::drawCallOutBoxBackground(juce::CallOutBox& box, juce::Graphics& g, const juce::Path& path,
                                              juce::Image& cachedShadow) {
    if (cachedShadow.isNull()) {
        cachedShadow =
            juce::Image(juce::Image::ARGB, juce::jmax(1, box.getWidth()), juce::jmax(1, box.getHeight()), true);
        juce::Graphics shadow(cachedShadow);
        drawPopoverShadow(shadow, path);
    }
    g.setOpacity(1.0f);
    g.drawImageAt(cachedShadow, 0, 0);
    paintPopoverPanel(g, path, themeOf(box));
}

} // namespace synth::theme
