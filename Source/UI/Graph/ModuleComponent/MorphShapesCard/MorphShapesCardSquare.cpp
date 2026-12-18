// MorphShapesCardSquare.cpp -- the card's map shape: it takes the card's whole width, and can be an exact square, by
// the module's own choice or the app-wide default (all Filter and LFO morph maps).
#include "MorphShapesCard.h"

namespace synth::ui {

namespace {
constexpr const char* kSquareKey = "squareMorphMaps";
// The dots' travel keeps its old height (118 px): that plus the room the dots keep from the border (2 x kDotInset),
// the margin above and the sliders, their bars and menu points below.
constexpr int kMapHeight = 176;
} // namespace

int MorphShapesCard::defaultMapHeight() noexcept { return kMapHeight; }

juce::Rectangle<int> MorphShapesCard::mapBoundsFor(int x, int y, int width, bool square) {
    if (!square)
        return {x, y, width, kMapHeight};
    const int side = juce::jmin(width, kMaxSquareSide);
    return {x + (width - side) / 2, y, side, MorphMap::squareHeightFor(side)};
}

bool MorphShapesCard::appSquareDefault() const {
    auto* properties = host_.appProperties ? host_.appProperties() : nullptr;
    return properties != nullptr && properties->getUserSettings() != nullptr &&
           properties->getUserSettings()->getBoolValue(kSquareKey, false);
}

bool MorphShapesCard::isSquareMap() const {
    return effectiveSquare(module_.getCardViewState().squareMap, appSquareDefault());
}

void MorphShapesCard::setSquareMap(bool square) {
    host_.rememberView([square](synth::CardViewState& state) { state.squareMap = square; });
    sync();
}

void MorphShapesCard::setSquareMapForAll(bool square) {
    if (auto* properties = host_.appProperties ? host_.appProperties() : nullptr;
        properties != nullptr && properties->getUserSettings() != nullptr) {
        properties->getUserSettings()->setValue(kSquareKey, square ? "1" : "0");
        properties->getUserSettings()->saveIfNeeded();
    }
    host_.rememberView([](synth::CardViewState& state) { state.squareMap.reset(); });
    sync();
}

/** The map's own right-click items, after the dot items (and alone on empty space): this module's choice, then the
    app-wide default. "Square map for all" turns the default on, or off when it is already on and this module follows
    it. */
void MorphShapesCard::extendMapMenu(juce::PopupMenu& menu) {
    juce::Component::SafePointer<juce::Component> alive(host_.card);
    const bool square = isSquareMap();
    const bool appSquare = appSquareDefault();
    const bool following = !module_.getCardViewState().squareMap.has_value();
    menu.addItem("Square map", true, square, [this, alive, square] {
        if (alive != nullptr)
            setSquareMap(!square);
    });
    const bool allOn = appSquare && following;
    menu.addItem("Square map for all", true, allOn, [this, alive, allOn] {
        if (alive != nullptr)
            setSquareMapForAll(!allOn);
    });
}

/** The map's full height now: the default plus the square's extra, which fades in with the choice. */
int MorphShapesCard::mapFullHeight(bool settling) const {
    const int extra = MorphMap::squareHeightFor(juce::jmin(lastMapWidth_, kMaxSquareSide)) - kMapHeight;
    return kMapHeight + squareFade_.height(extra, settling);
}

} // namespace synth::ui
