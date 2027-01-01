#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

namespace synth::ui {

enum class ModuleCategory; // UI/Graph/CableColour.h

/** The icon of a module family (the module library's section icon) in the family's cable colour, for a row or button
 *  that names a module on the canvas. Keeps the tinted copy until the theme changes. */
class FamilyIcon {
public:
    void set(std::optional<ModuleCategory> family) {
        if (family_ == family)
            return;
        family_ = family;
        drawable_.reset();
    }
    bool isSet() const noexcept { return family_.has_value(); }
    std::optional<ModuleCategory> get() const noexcept { return family_; }
    /** Call from the owner's lookAndFeelChanged(). */
    void themeChanged() { drawable_.reset(); }
    /** Draws nothing without the app's icons (headless). */
    void paint(juce::Graphics& g, juce::Component& themed, juce::Rectangle<float> area);

private:
    std::optional<ModuleCategory> family_;
    std::unique_ptr<juce::Drawable> drawable_;
};

} // namespace synth::ui
