#pragma once

// What the on-card layout editor asks of the card it lies over, a module card or a folded macro's face, as a handle
// over either. A handle rather than a base class: both cards' headers are widely included.

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

class MacroCardComponent;
class ModuleComponent;

namespace synth {
class CardBody;
}
namespace synth::cardbody {
struct BodyGeometry;
}

namespace synth::ui {

class OnCardSurface {
public:
    /** False for null or any other component. */
    explicit OnCardSurface(juce::Component* card);
    OnCardSurface(juce::Component& card) // implicit: a card is passed where its surface is asked for
        : OnCardSurface(&card) {}
    explicit operator bool() const noexcept { return module_ != nullptr || macro_ != nullptr; }
    const OnCardSurface* operator->() const noexcept { return this; }
    const OnCardSurface& operator*() const noexcept { return *this; }

    /** The band an outline of the card fills: from the card's outer edge inside `cardArea` in over its border (a
     *  folded macro's whole coloured rim, so no second line shows inside the outline). */
    struct Outline {
        juce::Rectangle<float> bounds;
        float radius = 0.0f;
        float width = 0.0f;
        float innerRadius = 0.0f;
    };
    Outline cardOutline(juce::Rectangle<float> cardArea, float themeRadius) const;

    /** The body the card draws now; null while it draws none. */
    synth::CardBody* getCardBody() const;
    synth::cardbody::BodyGeometry bodyGeometry() const;
    /** Where a lane control may be placed freely; empty for a face, which has no lanes. */
    juce::Rectangle<int> freePlaceArea() const;
    /** The buttons a face's footer row holds that are the card's own (the voices button). */
    std::vector<juce::Component*> footerExtras() const;
    /** Where the width tag ends on a macro's title strip (its right end, its middle); none on a module card. */
    std::optional<juce::Point<int>> widthTagEnd() const;
    /** The card's layout unit on the canvas ("n:<node>" or "m:<macro>"), and its macro (empty for a module card). */
    juce::String unitKey() const;
    juce::String macroId() const;
    /** Lays the whole card out `width` wide, as tall as that makes it. Stores nothing. */
    void layOutAtWidth(int width) const;
    /** While held, a resize leaves the body where it is (the editor places it). */
    void setLayoutHeld(bool held) const noexcept;
    /** `callback` runs when a face's body is rebuilt while the card stays (a module card is replaced instead). */
    void setBodyRebuiltCallback(std::function<void()> callback) const;

private:
    ModuleComponent* module_ = nullptr;
    MacroCardComponent* macro_ = nullptr;
};

} // namespace synth::ui
