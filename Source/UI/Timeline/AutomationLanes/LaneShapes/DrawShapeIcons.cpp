#include "DrawShapeIcons.h"

#include <cmath>

namespace synth::ui {

// Concern: the Draw shapes' stroke-path icons and the one routine that paints them.

namespace {

constexpr float kBox = 24.0f;
constexpr float kStroke = 1.8f;

void polyline(juce::Path& p, std::initializer_list<juce::Point<float>> pts) {
    bool first = true;
    for (auto pt : pts) {
        if (first)
            p.startNewSubPath(pt);
        else
            p.lineTo(pt);
        first = false;
    }
}

} // namespace

juce::Path drawShapeIconPath(DrawShape shape) {
    juce::Path p;
    switch (shape) {
    case DrawShape::Free:
        // A pen (body, then the tip) drawing a wobbly line under it.
        polyline(p, {{15.0f, 3.0f}, {21.0f, 9.0f}, {12.0f, 18.0f}, {6.0f, 19.0f}, {7.0f, 13.0f}});
        p.closeSubPath();
        p.startNewSubPath(3.0f, 21.0f);
        p.cubicTo(5.0f, 18.0f, 7.0f, 23.0f, 9.0f, 20.0f);
        p.cubicTo(11.0f, 17.0f, 12.0f, 21.0f, 13.0f, 20.0f);
        break;
    case DrawShape::Line:
        polyline(p, {{4.0f, 19.0f}, {20.0f, 5.0f}});
        break;
    case DrawShape::Sine:
        for (int i = 0; i <= 36; ++i) {
            const float x = 3.0f + 18.0f * (float)i / 36.0f;
            const float y = 12.0f - 6.0f * std::sin(6.2831853f * (float)i / 36.0f);
            if (i == 0)
                p.startNewSubPath(x, y);
            else
                p.lineTo(x, y);
        }
        break;
    case DrawShape::Triangle:
        polyline(p, {{3.0f, 17.0f}, {7.5f, 7.0f}, {12.0f, 17.0f}, {16.5f, 7.0f}, {21.0f, 17.0f}});
        break;
    case DrawShape::Saw:
        polyline(p, {{3.0f, 17.0f}, {11.0f, 7.0f}, {11.0f, 17.0f}, {19.0f, 7.0f}, {19.0f, 17.0f}});
        break;
    case DrawShape::Square:
        polyline(
            p,
            {{3.0f, 17.0f}, {3.0f, 7.0f}, {9.0f, 7.0f}, {9.0f, 17.0f}, {15.0f, 17.0f}, {15.0f, 7.0f}, {21.0f, 7.0f}});
        break;
    case DrawShape::Noise:
        polyline(p, {{3.0f, 13.0f},
                     {5.25f, 6.5f},
                     {7.5f, 16.0f},
                     {9.75f, 9.5f},
                     {12.0f, 18.5f},
                     {14.25f, 5.0f},
                     {16.5f, 14.5f},
                     {18.75f, 8.5f},
                     {21.0f, 12.0f}});
        break;
    case DrawShape::Steps:
        polyline(p, {{3.0f, 19.0f},
                     {8.0f, 19.0f},
                     {8.0f, 14.0f},
                     {13.0f, 14.0f},
                     {13.0f, 9.0f},
                     {18.0f, 9.0f},
                     {18.0f, 4.0f},
                     {22.0f, 4.0f}});
        break;
    case DrawShape::Formula:
        // f(x), slanted like a printed formula.
        p.startNewSubPath(9.5f, 5.5f);
        p.cubicTo(8.0f, 4.0f, 6.6f, 5.0f, 6.2f, 7.5f);
        p.lineTo(4.6f, 16.5f);
        p.cubicTo(4.2f, 19.0f, 3.0f, 20.0f, 1.5f, 18.8f);
        polyline(p, {{3.6f, 10.5f}, {8.2f, 10.5f}});
        p.startNewSubPath(12.6f, 6.0f);
        p.quadraticTo(9.0f, 12.0f, 10.8f, 19.0f);
        polyline(p, {{13.6f, 10.5f}, {17.6f, 16.0f}});
        polyline(p, {{18.0f, 10.5f}, {13.2f, 16.0f}});
        p.startNewSubPath(20.6f, 6.0f);
        p.quadraticTo(23.2f, 12.5f, 18.8f, 19.0f);
        break;
    }
    return p;
}

void paintDrawShapeIcon(juce::Graphics& g, DrawShape shape, juce::Rectangle<float> area, juce::Colour colour,
                        float alpha) {
    if (alpha <= 0.0f || area.isEmpty())
        return;
    const float scale = juce::jmin(area.getWidth(), area.getHeight()) / kBox;
    auto path = drawShapeIconPath(shape);
    path.applyTransform(juce::AffineTransform::scale(scale).translated(area.getCentreX() - kBox * scale * 0.5f,
                                                                       area.getCentreY() - kBox * scale * 0.5f));
    g.setColour(colour.withMultipliedAlpha(alpha));
    g.strokePath(path,
                 juce::PathStrokeType(kStroke * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::PopupMenu::Item drawYourOwnItem(int itemId, juce::Colour ink) {
    auto icon = std::make_unique<juce::DrawablePath>();
    icon->setPath(drawShapeIconPath(DrawShape::Free));
    icon->setFill(juce::Colours::transparentBlack);
    icon->setStrokeFill(ink);
    icon->setStrokeType(juce::PathStrokeType(kStroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::PopupMenu::Item item(kDrawYourOwn);
    item.itemID = itemId;
    item.image = std::move(icon);
    return item;
}

} // namespace synth::ui
