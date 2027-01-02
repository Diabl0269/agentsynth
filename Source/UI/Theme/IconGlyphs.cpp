#include "IconGlyphs.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <vector>

namespace synth::theme {

namespace {
// The drawable square of the transport glyphs is the shorter side of the area, inset by this
// fraction on every edge: a proportional inset on a SQUARE, never a fraction of the width applied to
// both axes (that flattened every glyph on a short bar).
constexpr float kGlyphInsetRatio = 0.24f;

juce::Rectangle<float> centredSquare(juce::Rectangle<float> area) {
    const float side = std::min(area.getWidth(), area.getHeight());
    return juce::Rectangle<float>(side, side).withCentre(area.getCentre());
}

juce::Rectangle<float> insetSquare(juce::Rectangle<float> area) {
    const auto square = centredSquare(area);
    return square.reduced(square.getWidth() * kGlyphInsetRatio);
}

void paintPunch(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto box = insetSquare(area).reduced(0.0f, 0.5f);
    const float foot = box.getWidth() * 0.24f;
    juce::Path brackets;
    const auto add = [&](float x, float footX) {
        brackets.startNewSubPath(footX, box.getY());
        brackets.lineTo(x, box.getY());
        brackets.lineTo(x, box.getBottom());
        brackets.lineTo(footX, box.getBottom());
    };
    add(box.getX(), box.getX() + foot);
    add(box.getRight(), box.getRight() - foot);
    g.strokePath(brackets, juce::PathStrokeType(juce::jmax(1.3f, box.getWidth() * 0.13f)));
    const float dot = box.getWidth() * 0.4f;
    g.fillEllipse(juce::Rectangle<float>(dot, dot).withCentre(box.getCentre()));
}

void paintPlay(juce::Graphics& g, juce::Rectangle<float> area) {
    // Optical centring: a triangle's visual mass sits left of its bounding box, so it is nudged right
    // and kept narrower than it is tall.
    const auto glyphArea = insetSquare(area);
    const auto tri = glyphArea.withTrimmedLeft(glyphArea.getWidth() * 0.12f);
    juce::Path triangle;
    triangle.addTriangle(tri.getX(), tri.getY(), tri.getX(), tri.getBottom(), tri.getRight(), tri.getCentreY());
    g.fillPath(triangle);
}

void paintStop(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto glyphArea = insetSquare(area);
    g.fillRoundedRectangle(glyphArea.reduced(glyphArea.getWidth() * 0.06f), 1.5f);
}

void paintLoop(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto glyphArea = insetSquare(area);
    const float radius = glyphArea.getWidth() * 0.5f;
    const auto centre = glyphArea.getCentre();
    constexpr float kGapStartRadians = juce::MathConstants<float>::pi * 0.15f;
    constexpr float kGapEndRadians = juce::MathConstants<float>::pi * 1.85f;

    juce::Path loopPath;
    loopPath.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, kGapStartRadians, kGapEndRadians, true);
    const float strokeWidth = juce::jmax(1.4f, radius * 0.3f);
    g.strokePath(loopPath,
                 juce::PathStrokeType(strokeWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // A small arrowhead at the arc's start so the bracket reads as a loop, not a plain "C". Sized off
    // the radius so it scales with the button instead of overwhelming a small one.
    const auto tip = centre.translated(radius * std::sin(kGapStartRadians), -radius * std::cos(kGapStartRadians));
    const float arrow = juce::jmax(2.0f, radius * 0.5f);
    juce::Path arrowHead;
    arrowHead.addTriangle(tip.x - arrow, tip.y - arrow * 0.65f, tip.x + arrow, tip.y, tip.x - arrow * 0.35f,
                          tip.y + arrow * 1.15f);
    g.fillPath(arrowHead);
}

void paintReturnToStart(juce::Graphics& g, juce::Rectangle<float> area) {
    // "Skip to start": a bar on the left edge with a left-pointing triangle against it.
    const auto glyphArea = insetSquare(area);
    const float barWidth = juce::jmax(1.5f, glyphArea.getWidth() * 0.16f);
    g.fillRect(glyphArea.getX(), glyphArea.getY(), barWidth, glyphArea.getHeight());
    const auto tri = glyphArea.withTrimmedLeft(barWidth + glyphArea.getWidth() * 0.08f);
    juce::Path triangle;
    triangle.addTriangle(tri.getRight(), tri.getY(), tri.getRight(), tri.getBottom(), tri.getX(), tri.getCentreY());
    g.fillPath(triangle);
}

void paintMetronome(juce::Graphics& g, juce::Rectangle<float> area) {
    // A plain "quarter note" glyph (notehead + stem): asset-free and distinct at a glance from the
    // record circle, proportioned as a group inside the square so it reads as a note rather than a
    // blob hugging one corner. The note (head and the stem on its right edge) is narrower than the
    // square, so it is centred across it: its ink's box shares the square's centre.
    const auto glyphArea = insetSquare(area);
    const float headWidth = glyphArea.getWidth() * 0.58f;
    const float headHeight = headWidth * 0.72f;
    const juce::Rectangle<float> head(glyphArea.getCentreX() - headWidth * 0.5f, glyphArea.getBottom() - headHeight,
                                      headWidth, headHeight);
    g.fillEllipse(head);
    const float stemWidth = juce::jmax(1.0f, headWidth * 0.18f);
    g.fillRect(head.getRight() - stemWidth, glyphArea.getY(), stemWidth, glyphArea.getHeight() - headHeight * 0.5f);
}

void paintCross(juce::Graphics& g, juce::Rectangle<float> inner) {
    g.drawLine(inner.getX(), inner.getY(), inner.getRight(), inner.getBottom(), 1.6f);
    g.drawLine(inner.getX(), inner.getBottom(), inner.getRight(), inner.getY(), 1.6f);
}

// The head sits higher in the square than the point is low, so the finished ink is moved onto the square's centre. The
// joints are round: a mitred point would spill out of the square.
void paintPin(juce::Graphics& g, juce::Rectangle<float> area, bool pinned) {
    const auto square = centredSquare(area);
    const float headR = square.getWidth() * 0.22f;
    const auto centre = square.getCentre();
    juce::Path pin;
    pin.addEllipse(centre.x - headR, square.getY() + headR * 0.4f, headR * 2.0f, headR * 2.0f);
    pin.addTriangle(centre.x - headR * 0.7f, square.getY() + headR * 1.8f, centre.x + headR * 0.7f,
                    square.getY() + headR * 1.8f, centre.x, square.getBottom());
    juce::Path ink;
    if (pinned) {
        ink = pin;
        ink.applyTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi * 0.25f));
    } else {
        juce::PathStrokeType(1.4f, juce::PathStrokeType::curved).createStrokedPath(ink, pin);
    }
    g.fillPath(ink, juce::AffineTransform::translation(centre - ink.getBounds().getCentre()));
}

// Three dots drawn rather than a text ellipsis, so the glyph never depends on font coverage.
void paintMenuDots(juce::Graphics& g, juce::Rectangle<float> area) {
    constexpr float dot = 2.5f;
    for (int i = -1; i <= 1; ++i)
        g.fillEllipse(juce::Rectangle<float>(dot, dot).withCentre(area.getCentre().translated((float)i * 4.5f, 0.0f)));
}

// One period of a waveform, stroked across the glyph's wide box (twice as wide as it is tall, centred in `area`). The
// shapes are polylines so a headless build draws them like the app.
juce::Rectangle<float> waveBox(juce::Rectangle<float> area) {
    const float height = std::min(area.getHeight() * 0.7f, area.getWidth() * 0.4f);
    return juce::Rectangle<float>(std::min(area.getWidth() - 2.0f, height * 2.0f), height).withCentre(area.getCentre());
}

void strokePoints(juce::Graphics& g, const std::vector<juce::Point<float>>& points, juce::Rectangle<float> box) {
    juce::Path path;
    for (size_t i = 0; i < points.size(); ++i) {
        const float x = box.getX() + points[i].x * box.getWidth();
        const float y = box.getBottom() - points[i].y * box.getHeight();
        if (i == 0)
            path.startNewSubPath(x, y);
        else
            path.lineTo(x, y);
    }
    g.strokePath(path, juce::PathStrokeType(1.3f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
}

void paintShape(juce::Graphics& g, Glyph glyph, juce::Rectangle<float> area) {
    const auto box = waveBox(area);
    switch (glyph) {
    case Glyph::ShapeSine: {
        std::vector<juce::Point<float>> points;
        for (int i = 0; i <= 24; ++i) {
            const float t = (float)i / 24.0f;
            points.push_back({t, 0.5f + 0.5f * std::sin(t * juce::MathConstants<float>::twoPi)});
        }
        strokePoints(g, points, box);
        break;
    }
    case Glyph::ShapeTriangle:
        strokePoints(g, {{0.0f, 0.5f}, {0.25f, 1.0f}, {0.75f, 0.0f}, {1.0f, 0.5f}}, box);
        break;
    case Glyph::ShapeSaw:
        strokePoints(g, {{0.0f, 0.0f}, {0.5f, 1.0f}, {0.5f, 0.0f}, {1.0f, 1.0f}}, box);
        break;
    case Glyph::ShapeSquare:
        strokePoints(g, {{0.0f, 0.0f}, {0.0f, 1.0f}, {0.5f, 1.0f}, {0.5f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}}, box);
        break;
    case Glyph::ShapeRandom:
        strokePoints(g,
                     {{0.0f, 0.55f},
                      {0.2f, 0.55f},
                      {0.2f, 1.0f},
                      {0.4f, 1.0f},
                      {0.4f, 0.1f},
                      {0.6f, 0.1f},
                      {0.6f, 0.75f},
                      {0.8f, 0.75f},
                      {0.8f, 0.3f},
                      {1.0f, 0.3f}},
                     box);
        break;
    case Glyph::ShapeCustom: {
        const std::vector<juce::Point<float>> points{{0.0f, 0.3f}, {0.3f, 0.9f}, {0.6f, 0.2f}, {1.0f, 0.7f}};
        strokePoints(g, points, box);
        for (const auto& p : points)
            g.fillEllipse(
                juce::Rectangle<float>(3.0f, 3.0f)
                    .withCentre({box.getX() + p.x * box.getWidth(), box.getBottom() - p.y * box.getHeight()}));
        break;
    }
    default:
        break;
    }
}

void paintEye(juce::Graphics& g, juce::Rectangle<float> bounds, bool hidden) {
    const auto area = juce::Rectangle<float>(14.0f, 9.0f).withCentre(bounds.getCentre());
    juce::Path lid;
    lid.startNewSubPath(area.getX(), area.getCentreY());
    lid.quadraticTo(area.getCentreX(), area.getY() - 4.0f, area.getRight(), area.getCentreY());
    lid.quadraticTo(area.getCentreX(), area.getBottom() + 4.0f, area.getX(), area.getCentreY());
    g.strokePath(lid, juce::PathStrokeType(1.2f));
    g.fillEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre(area.getCentre()));
    if (hidden)
        g.drawLine(area.getX() + 1.0f, area.getBottom() + 1.5f, area.getRight() - 1.0f, area.getY() - 1.5f, 1.4f);
}

// A window whose left strip is filled while the pane is open and only divided off while it is closed.
void paintSidePane(juce::Graphics& g, juce::Rectangle<float> area, bool open) {
    const auto glyph = juce::Rectangle<float>(14.0f, 11.0f).withCentre(area.getCentre());
    g.drawRoundedRectangle(glyph, 1.5f, 1.2f);
    const auto strip = glyph.withWidth(5.0f);
    if (open)
        g.fillRect(strip.reduced(0.6f));
    else
        g.fillRect(strip.getRight() - 0.6f, glyph.getY() + 1.0f, 1.2f, glyph.getHeight() - 2.0f);
}

// The lane header markers are drawn on a 14 x 14 grid and scaled to the area's shorter side.
void paintLaneMarker(juce::Graphics& g, juce::Rectangle<float> area, bool mod) {
    const auto square = centredSquare(area);
    const float scale = square.getWidth() / 14.0f;
    const auto at = [&](float x, float y) {
        return juce::Point<float>(square.getX() + x * scale, square.getY() + y * scale);
    };
    const juce::PathStrokeType stroke(1.8f * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path path;
    if (mod) {
        path.startNewSubPath(at(1, 7));
        path.cubicTo(at(3, 1), at(5, 1), at(7, 7));
        path.cubicTo(at(9, 13), at(11, 13), at(13, 7));
        g.strokePath(path, stroke);
        return;
    }
    path.startNewSubPath(at(1, 11.5f));
    path.lineTo(at(5, 4.5f));
    path.lineTo(at(9, 8.5f));
    path.lineTo(at(13, 2.5f));
    g.strokePath(path, stroke);
    for (const auto dot : {at(5, 4.5f), at(9, 8.5f)})
        g.fillEllipse(juce::Rectangle<float>(3.2f * scale, 3.2f * scale).withCentre(dot));
}

// Two opposite arrows on a 16 x 16 grid drawn at 14 px (the size of the other fixed-size glyphs), so the swap
// icon matches the decided design at any button size.
void paintSwap(juce::Graphics& g, juce::Rectangle<float> area) {
    const float side = std::min(14.0f, std::min(area.getWidth(), area.getHeight()));
    const auto square = juce::Rectangle<float>(side, side).withCentre(area.getCentre());
    const float scale = side / 16.0f;
    const auto at = [&](float x, float y) {
        return juce::Point<float>(square.getX() + x * scale, square.getY() + y * scale);
    };
    juce::Path path;
    path.startNewSubPath(at(2, 6));
    path.lineTo(at(11, 6));
    path.startNewSubPath(at(8, 3));
    path.lineTo(at(11, 6));
    path.lineTo(at(8, 9));
    path.startNewSubPath(at(14, 10));
    path.lineTo(at(5, 10));
    path.startNewSubPath(at(8, 13));
    path.lineTo(at(5, 10));
    path.lineTo(at(8, 7));
    g.strokePath(path, juce::PathStrokeType(1.6f * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// Two linked pill-shaped rings in a row, turned a quarter of a right angle, on a 24 x 24 grid drawn at 14 px like the
// other fixed-size glyphs.
void paintLink(juce::Graphics& g, juce::Rectangle<float> area) {
    const float side = std::min(14.0f, std::min(area.getWidth(), area.getHeight()));
    const auto square = juce::Rectangle<float>(side, side).withCentre(area.getCentre());
    const float scale = side / 24.0f;
    const auto ring = juce::Rectangle<float>(12.0f * scale, 7.0f * scale);
    juce::Path links;
    links.addRoundedRectangle(ring.withCentre({8.0f * scale, 12.0f * scale}), 3.5f * scale);
    links.addRoundedRectangle(ring.withCentre({16.0f * scale, 12.0f * scale}), 3.5f * scale);
    links.applyTransform(
        juce::AffineTransform::rotation(-juce::MathConstants<float>::pi / 4.0f, 12.0f * scale, 12.0f * scale)
            .translated(square.getX(), square.getY()));
    g.strokePath(links,
                 juce::PathStrokeType(2.2f * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// A loudspeaker with two waves, on a 24 x 24 grid drawn at 14 px like Link.
void paintSpeaker(juce::Graphics& g, juce::Rectangle<float> area) {
    const float side = std::min(14.0f, std::min(area.getWidth(), area.getHeight()));
    const auto square = juce::Rectangle<float>(side, side).withCentre(area.getCentre());
    const auto place = juce::AffineTransform::scale(side / 24.0f).translated(square.getX(), square.getY());
    juce::Path body;
    body.startNewSubPath(3.0f, 9.0f);
    body.lineTo(7.0f, 9.0f);
    body.lineTo(12.0f, 4.0f);
    body.lineTo(12.0f, 20.0f);
    body.lineTo(7.0f, 15.0f);
    body.lineTo(3.0f, 15.0f);
    body.closeSubPath();
    g.fillPath(body, place);
    juce::Path waves;
    const float from = juce::MathConstants<float>::pi * 0.25f;
    const float to = juce::MathConstants<float>::pi * 0.75f;
    for (const float radius : {4.5f, 9.0f})
        waves.addCentredArc(12.0f, 12.0f, radius, radius, 0.0f, from, to, true);
    g.strokePath(waves, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), place);
}

// The Speaker's body with a cross where its waves were, the whole shape centred on the 24 x 24 grid.
void paintMute(juce::Graphics& g, juce::Rectangle<float> area) {
    const float side = std::min(14.0f, std::min(area.getWidth(), area.getHeight()));
    const auto square = juce::Rectangle<float>(side, side).withCentre(area.getCentre());
    const auto place = juce::AffineTransform::scale(side / 24.0f).translated(square.getX(), square.getY());
    juce::Path body;
    body.startNewSubPath(1.5f, 9.0f);
    body.lineTo(6.5f, 9.0f);
    body.lineTo(12.5f, 4.0f);
    body.lineTo(12.5f, 20.0f);
    body.lineTo(6.5f, 15.0f);
    body.lineTo(1.5f, 15.0f);
    body.closeSubPath();
    g.fillPath(body, place);
    juce::Path cross;
    cross.startNewSubPath(16.0f, 9.0f);
    cross.lineTo(21.5f, 15.0f);
    cross.startNewSubPath(21.5f, 9.0f);
    cross.lineTo(16.0f, 15.0f);
    g.strokePath(cross, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), place);
}

// A short cable, an open plug at the left and a filled one at the right, on a 24 x 24 grid drawn at 14 px like Link.
void paintCable(juce::Graphics& g, juce::Rectangle<float> area) {
    const float side = std::min(14.0f, std::min(area.getWidth(), area.getHeight()));
    const auto square = juce::Rectangle<float>(side, side).withCentre(area.getCentre());
    const auto place = juce::AffineTransform::scale(side / 24.0f).translated(square.getX(), square.getY());
    const juce::PathStrokeType stroke(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path open;
    open.addEllipse(2.0f, 9.0f, 6.0f, 6.0f);
    g.strokePath(open, stroke, place);
    juce::Path filled;
    filled.addEllipse(16.0f, 9.0f, 6.0f, 6.0f);
    g.fillPath(filled, place);
    juce::Path line;
    line.startNewSubPath(8.0f, 12.0f);
    line.lineTo(16.0f, 12.0f);
    g.strokePath(line, stroke, place);
}

// The line icons share one frame: a 16 x 16 grid drawn at 14 px (never larger, so a bigger button keeps the same
// drawing), a 1.6 line with round ends and joins.
struct LineFrame {
    juce::Rectangle<float> square;
    float scale;
    juce::Point<float> at(float x, float y) const { return {square.getX() + x * scale, square.getY() + y * scale}; }
    juce::PathStrokeType stroke() const {
        return juce::PathStrokeType(1.6f * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    }
};

LineFrame lineFrame(juce::Rectangle<float> area) {
    const float side = std::min(14.0f, std::min(area.getWidth(), area.getHeight()));
    const auto square = juce::Rectangle<float>(side, side).withCentre(area.getCentre());
    return {square, side / 16.0f};
}

void paintPlus(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    juce::Path path;
    path.startNewSubPath(f.at(8, 2.5f));
    path.lineTo(f.at(8, 13.5f));
    path.startNewSubPath(f.at(2.5f, 8));
    path.lineTo(f.at(13.5f, 8));
    g.strokePath(path, f.stroke());
}

// Two facing pages and the spine, on the 16 px grid.
void paintKnowledge(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    auto book = juce::Drawable::parseSVGPath(
        "M8 4C6.6 2.9 4.4 2.6 2 3v9.5c2.4-.4 4.6-.1 6 1 1.4-1.1 3.6-1.4 6-1V3c-2.4-.4-4.6-.1-6 1ZM8 4v9.5");
    book.applyTransform(juce::AffineTransform::scale(f.scale).translated(f.square.getX(), f.square.getY()));
    g.strokePath(book, f.stroke());
}

// One wave in dashes, as the curve editor draws the line it stands for.
void paintDashedLine(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    juce::Path wave;
    wave.startNewSubPath(f.at(1.5f, 10.5f));
    wave.cubicTo(f.at(4.5f, 1.5f), f.at(6.5f, 1.5f), f.at(8, 8));
    wave.cubicTo(f.at(9.5f, 14.5f), f.at(11.5f, 14.5f), f.at(14.5f, 5.5f));
    const float dashes[] = {2.6f * f.scale, 2.4f * f.scale};
    juce::Path dashed;
    f.stroke().createDashedStroke(dashed, wave, dashes, 2);
    g.fillPath(dashed);
}

void paintClock(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    juce::Path path;
    path.addEllipse(juce::Rectangle<float>(12.0f * f.scale, 12.0f * f.scale).withCentre(f.at(8, 8)));
    path.startNewSubPath(f.at(8, 4.6f));
    path.lineTo(f.at(8, 8));
    path.lineTo(f.at(10.4f, 9.5f));
    g.strokePath(path, f.stroke());
}

void paintExport(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    juce::Path path;
    path.startNewSubPath(f.at(2.5f, 9.5f)); // the tray: open at the top, the arrow leaves through it
    path.lineTo(f.at(2.5f, 13.5f));
    path.lineTo(f.at(13.5f, 13.5f));
    path.lineTo(f.at(13.5f, 9.5f));
    path.startNewSubPath(f.at(8, 10.5f)); // the arrow
    path.lineTo(f.at(8, 2));
    path.startNewSubPath(f.at(4.8f, 5.2f));
    path.lineTo(f.at(8, 2));
    path.lineTo(f.at(11.2f, 5.2f));
    g.strokePath(path, f.stroke());
}

// A box open at its top right with an arrow leaving through the opening: open this in its own window.
void paintDetach(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    const float pi = juce::MathConstants<float>::pi;
    juce::Path path;
    const auto corner = [&](float cx, float cy, float from, float to) {
        const auto centre = f.at(cx, cy);
        path.addCentredArc(centre.x, centre.y, 1.5f * f.scale, 1.5f * f.scale, 0.0f, from, to);
    };
    path.startNewSubPath(f.at(6.5f, 3));
    path.lineTo(f.at(4, 3));
    corner(4, 4.5f, 2.0f * pi, 1.5f * pi);
    path.lineTo(f.at(2.5f, 11.5f));
    corner(4, 11.5f, 1.5f * pi, pi);
    path.lineTo(f.at(11, 13));
    corner(11, 11.5f, pi, 0.5f * pi);
    path.lineTo(f.at(12.5f, 9.5f));
    path.startNewSubPath(f.at(8.5f, 7.5f)); // the arrow
    path.lineTo(f.at(13.5f, 2.5f));
    path.startNewSubPath(f.at(9.5f, 2.5f));
    path.lineTo(f.at(13.5f, 2.5f));
    path.lineTo(f.at(13.5f, 6.5f));
    g.strokePath(path, f.stroke());
}

void paintSend(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    juce::Path path;
    path.startNewSubPath(f.at(14, 2));
    path.lineTo(f.at(2, 7.2f));
    path.lineTo(f.at(6.8f, 9.2f));
    path.lineTo(f.at(8.8f, 14));
    path.closeSubPath();
    path.startNewSubPath(f.at(14, 2));
    path.lineTo(f.at(6.8f, 9.2f));
    g.strokePath(path, f.stroke());
}

void paintRetry(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    juce::Path path;
    const auto centre = f.at(8, 8);
    const float radius = 5.2f * f.scale;
    path.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, juce::MathConstants<float>::halfPi * 0.9f,
                       juce::MathConstants<float>::twoPi + 0.35f, true);
    path.startNewSubPath(f.at(13.4f, 2.6f));
    path.lineTo(f.at(13.0f, 6.3f));
    path.lineTo(f.at(9.4f, 5.6f));
    g.strokePath(path, f.stroke());
}

// A head pointing left on a line that hooks down at its right end: the reply arrow.
void paintReply(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    juce::Path path;
    path.startNewSubPath(f.at(6.6f, 3.4f));
    path.lineTo(f.at(3.2f, 6.8f));
    path.lineTo(f.at(6.6f, 10.2f));
    path.startNewSubPath(f.at(3.2f, 6.8f));
    path.lineTo(f.at(9.6f, 6.8f));
    path.quadraticTo(f.at(13.0f, 6.8f), f.at(13.0f, 10.2f));
    path.lineTo(f.at(13.0f, 12.6f));
    g.strokePath(path, f.stroke());
}

// A speech bubble with a plus inside it: add this reply to the message.
void paintReplyAdd(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    juce::Path bubble;
    bubble.addRoundedRectangle(f.square.getX() + 1.5f * f.scale, f.square.getY() + 2.0f * f.scale, 13.0f * f.scale,
                               9.0f * f.scale, 2.0f * f.scale);
    bubble.startNewSubPath(f.at(5.0f, 11.0f));
    bubble.lineTo(f.at(4.0f, 14.2f));
    bubble.lineTo(f.at(8.0f, 11.0f));
    g.strokePath(bubble, f.stroke());
    juce::Path plus;
    plus.startNewSubPath(f.at(8.0f, 4.4f));
    plus.lineTo(f.at(8.0f, 8.6f));
    plus.startNewSubPath(f.at(5.9f, 6.5f));
    plus.lineTo(f.at(10.1f, 6.5f));
    g.strokePath(plus, f.stroke());
}

// A pencil on the diagonal, tip at the lower left: edit the message it sits on.
void paintEdit(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    juce::Path path;
    path.startNewSubPath(f.at(2.6f, 13.4f)); // the tip
    path.lineTo(f.at(3.2f, 10.2f));
    path.lineTo(f.at(10.6f, 2.8f));
    path.lineTo(f.at(13.2f, 5.4f));
    path.lineTo(f.at(5.8f, 12.8f));
    path.closeSubPath();
    path.startNewSubPath(f.at(9.0f, 4.4f)); // the line between the eraser end and the barrel
    path.lineTo(f.at(11.6f, 7.0f));
    g.strokePath(path, f.stroke());
}

// One note standing between two beat lines, on a 14 x 14 grid.
void paintSync(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto square = centredSquare(area);
    const float scale = square.getWidth() / 14.0f;
    const auto at = [&](float x, float y) {
        return juce::Point<float>(square.getX() + x * scale, square.getY() + y * scale);
    };
    juce::Path lines;
    for (const float x : {1.5f, 12.5f}) {
        lines.startNewSubPath(at(x, 2.0f));
        lines.lineTo(at(x, 12.0f));
    }
    lines.startNewSubPath(at(8.4f, 9.2f));
    lines.lineTo(at(8.4f, 2.6f));
    g.strokePath(lines,
                 juce::PathStrokeType(1.3f * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.fillEllipse(juce::Rectangle<float>(3.6f * scale, 2.7f * scale).withCentre(at(6.8f, 9.6f)));
}

// Two beamed eighth notes: filled heads, a stem up from each and a beam across the tops.
void paintNote(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    const float headW = 4.4f * f.scale, headH = 3.4f * f.scale, stemH = 8.6f * f.scale;
    const juce::Point<float> heads[] = {f.at(4.4f, 12.4f), f.at(11.6f, 11.0f)};
    juce::Path filled;
    for (const auto& h : heads)
        filled.addEllipse(juce::Rectangle<float>(headW, headH).withCentre(h));
    g.fillPath(filled);
    juce::Path stems;
    for (const auto& h : heads) {
        const float x = h.x + headW * 0.5f - 0.5f * f.scale;
        stems.startNewSubPath(x, h.y);
        stems.lineTo(x, h.y - stemH);
    }
    g.strokePath(stems, f.stroke());
    const float x0 = heads[0].x + headW * 0.5f - 0.5f * f.scale, x1 = heads[1].x + headW * 0.5f - 0.5f * f.scale;
    juce::Path beam;
    beam.startNewSubPath(x0, heads[0].y - stemH);
    beam.lineTo(x1, heads[1].y - stemH);
    g.strokePath(beam, juce::PathStrokeType(2.2f * f.scale, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
}

void paintPerson(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto f = lineFrame(area);
    juce::Path path;
    path.addEllipse(juce::Rectangle<float>(5.2f * f.scale, 5.2f * f.scale).withCentre(f.at(8, 5.2f)));
    const auto shoulders = f.at(8, 14);
    path.addCentredArc(shoulders.x, shoulders.y, 5.2f * f.scale, 4.4f * f.scale, 0.0f,
                       -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    g.strokePath(path, f.stroke());
}

// The social marks are the website's SVG drawings: a path set on a square grid (16 for the GitHub mark, 20 for the
// rest), drawn at up to 18 px like the site. `stroke` is the line width on that grid, 0 for a filled mark.
struct SocialShape {
    const char* path;
    bool filled; // fill the path instead of stroking it
};

void paintSocial(juce::Graphics& g, juce::Rectangle<float> area, float grid, float stroke,
                 std::initializer_list<SocialShape> shapes, std::initializer_list<juce::Point<float>> dots = {}) {
    const float side = std::min(18.0f, std::min(area.getWidth(), area.getHeight()));
    const auto square = juce::Rectangle<float>(side, side).withCentre(area.getCentre());
    const float scale = side / grid;
    const auto toArea = juce::AffineTransform::scale(scale).translated(square.getX(), square.getY());
    for (const auto& shape : shapes) {
        auto path = juce::Drawable::parseSVGPath(shape.path);
        path.applyTransform(toArea);
        if (shape.filled)
            g.fillPath(path);
        else
            g.strokePath(path, juce::PathStrokeType(stroke * scale, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
    }
    for (const auto dot : dots)
        g.fillEllipse(juce::Rectangle<float>(1.8f * scale, 1.8f * scale)
                          .withCentre({square.getX() + dot.x * scale, square.getY() + dot.y * scale}));
}

void paintSocialGlyph(juce::Graphics& g, Glyph glyph, juce::Rectangle<float> area) {
    switch (glyph) {
    case Glyph::SocialDiscord:
        paintSocial(
            g, area, 20.0f, 1.6f,
            {{"M3.5 4.5a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2h-6.8L5 17.5v-2A2 2 0 0 1 3.5 13.5Z", false}},
            {{7.6f, 9.0f}, {12.4f, 9.0f}});
        break;
    case Glyph::SocialYouTube:
        paintSocial(g, area, 20.0f, 1.6f,
                    {{"M4.5 4.5h11a3 3 0 0 1 3 3v5a3 3 0 0 1-3 3h-11a3 3 0 0 1-3-3v-5a3 3 0 0 1 3-3Z", false},
                     {"M8.3 7.7v5.6l5-2.8-5-2.8Z", true}});
        break;
    case Glyph::SocialGitHub:
        paintSocial(
            g, area, 16.0f, 0.0f,
            {{"M8 0c4.42 0 8 3.58 8 8a8.013 8.013 0 0 1-5.45 7.59c-.4.08-.55-.17-.55-.38 0-.27.01-1.13.01-2.2 "
              "0-.75-.25-1.23-.54-1.48 1.78-.2 3.65-.88 3.65-3.95 0-.88-.31-1.59-.82-2.15.08-.2.36-1.02-.08-2.12 0 "
              "0-.67-.22-2.2.82-.64-.18-1.32-.27-2-.27s-1.36.09-2 .27c-1.53-1.03-2.2-.82-2.2-.82-.44 1.1-.16 1.92-.08 "
              "2.12-.51.56-.82 1.28-.82 2.15 0 3.06 1.86 3.75 3.64 3.95-.23.2-.44.55-.51 "
              "1.07-.46.21-1.61.55-2.33-.66-.15-.24-.6-.83-1.23-.82-.67.01-.27.38.01.53.34.19.73.9.82 1.13.16.45.68 "
              "1.31 2.69.94 0 .67.01 1.3.01 1.49 0 .21-.15.45-.55.38A7.995 7.995 0 0 1 0 8c0-4.42 3.58-8 8-8Z",
              true}});
        break;
    case Glyph::SocialTikTok:
        paintSocial(g, area, 20.0f, 1.6f,
                    {{"M11 2.5v10.8a3.2 3.2 0 1 1-2.4-3.1", false}, {"M11 2.5c.3 2.4 2 4.1 4.4 4.3", false}});
        break;
    case Glyph::SocialInstagram:
        paintSocial(g, area, 20.0f, 1.6f,
                    {{"M7 2.5h6a4.5 4.5 0 0 1 4.5 4.5v6a4.5 4.5 0 0 1-4.5 4.5h-6a4.5 4.5 0 0 1-4.5-4.5v-6a4.5 4.5 0 0 "
                      "1 4.5-4.5Z",
                      false},
                     {"M10 6.4a3.6 3.6 0 1 1 0 7.2a3.6 3.6 0 1 1 0-7.2Z", false}},
                    {{14.6f, 5.4f}});
        break;
    default:
        break;
    }
}
} // namespace

// The two clip views on a 14 px grid: the drum grid's pads, or the piano roll's note bars.
static void paintViewGlyph(juce::Graphics& g, bool drumGrid, juce::Rectangle<float> area) {
    const auto box = area.withSizeKeepingCentre(juce::jmin(area.getWidth(), area.getHeight()),
                                                juce::jmin(area.getWidth(), area.getHeight()));
    const float unit = box.getWidth() / 14.0f;
    const auto bar = [&](float x, float y, float w, float h) {
        g.fillRoundedRectangle(box.getX() + x * unit, box.getY() + y * unit, w * unit, h * unit, unit);
    };
    if (drumGrid) {
        for (int row = 0; row < 2; ++row)
            for (int col = 0; col < 3; ++col)
                bar(0.5f + 4.6f * (float)col, 2.5f + 5.0f * (float)row, 3.8f, 4.0f);
        return;
    }
    bar(0.5f, 9.5f, 6.0f, 2.8f);
    bar(4.0f, 5.6f, 6.0f, 2.8f);
    bar(7.5f, 1.7f, 6.0f, 2.8f);
}

void paintGlyph(juce::Graphics& g, Glyph glyph, juce::Rectangle<float> area, juce::Colour colour) {
    g.setColour(colour);
    switch (glyph) {
    case Glyph::Play:
        paintPlay(g, area);
        break;
    case Glyph::Stop:
        paintStop(g, area);
        break;
    case Glyph::RecordIdle:
        g.drawEllipse(insetSquare(area).reduced(0.75f), 1.5f);
        break;
    case Glyph::RecordOn:
        g.fillEllipse(insetSquare(area));
        break;
    case Glyph::Punch:
        paintPunch(g, area);
        break;
    case Glyph::Loop:
        paintLoop(g, area);
        break;
    case Glyph::ReturnToStart:
        paintReturnToStart(g, area);
        break;
    case Glyph::Metronome:
        paintMetronome(g, area);
        break;
    case Glyph::Close:
        paintCross(g, centredSquare(area).reduced(centredSquare(area).getWidth() * 0.22f));
        break;
    case Glyph::Delete:
        paintCross(g, centredSquare(area).reduced(centredSquare(area).getWidth() * 0.3f));
        break;
    case Glyph::Pin:
        paintPin(g, area, false);
        break;
    case Glyph::PinOn:
        paintPin(g, area, true);
        break;
    case Glyph::MenuDots:
        paintMenuDots(g, area);
        break;
    case Glyph::EyeOpen:
        paintEye(g, area, false);
        break;
    case Glyph::EyeHidden:
        paintEye(g, area, true);
        break;
    case Glyph::SidePane:
        paintSidePane(g, area, false);
        break;
    case Glyph::SidePaneOpen:
        paintSidePane(g, area, true);
        break;
    case Glyph::ShapeSine:
    case Glyph::ShapeTriangle:
    case Glyph::ShapeSaw:
    case Glyph::ShapeSquare:
    case Glyph::ShapeRandom:
    case Glyph::ShapeCustom:
        paintShape(g, glyph, area);
        break;
    case Glyph::LaneAutomation:
        paintLaneMarker(g, area, false);
        break;
    case Glyph::LaneMod:
        paintLaneMarker(g, area, true);
        break;
    case Glyph::Swap:
        paintSwap(g, area);
        break;
    case Glyph::Detach:
        paintDetach(g, area);
        break;
    case Glyph::Link:
        paintLink(g, area);
        break;
    case Glyph::Speaker:
        paintSpeaker(g, area);
        break;
    case Glyph::Mute:
        paintMute(g, area);
        break;
    case Glyph::Cable:
        paintCable(g, area);
        break;
    case Glyph::Plus:
        paintPlus(g, area);
        break;
    case Glyph::Clock:
        paintClock(g, area);
        break;
    case Glyph::Export:
        paintExport(g, area);
        break;
    case Glyph::Send:
        paintSend(g, area);
        break;
    case Glyph::Person:
        paintPerson(g, area);
        break;
    case Glyph::Retry:
        paintRetry(g, area);
        break;
    case Glyph::Knowledge:
        paintKnowledge(g, area);
        break;
    case Glyph::Note:
        paintNote(g, area);
        break;
    case Glyph::Reply:
        paintReply(g, area);
        break;
    case Glyph::ReplyAdd:
        paintReplyAdd(g, area);
        break;
    case Glyph::Edit:
        paintEdit(g, area);
        break;
    case Glyph::Sync:
        paintSync(g, area);
        break;
    case Glyph::DashedLine:
        paintDashedLine(g, area);
        break;
    case Glyph::ViewDrumGrid:
    case Glyph::ViewNotes:
        paintViewGlyph(g, glyph == Glyph::ViewDrumGrid, area);
        break;
    case Glyph::SocialDiscord:
    case Glyph::SocialYouTube:
    case Glyph::SocialGitHub:
    case Glyph::SocialTikTok:
    case Glyph::SocialInstagram:
        paintSocialGlyph(g, glyph, area);
        break;
    }
}

// Named for the Sync pills, which need this one glyph and not the whole list.
extern const Glyph kSyncGlyph;
const Glyph kSyncGlyph = Glyph::Sync;

} // namespace synth::theme
