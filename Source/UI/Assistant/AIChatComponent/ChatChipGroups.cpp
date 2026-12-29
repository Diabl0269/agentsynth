#include "ChatChipGroups.h"

namespace synth::chipgroups {

// Concern: which shown parts make one chip, what a group of them is called, and each kind's glyph and colour.

using ThingKind = selectionctx::Kind;
using selectionctx::Part;

namespace {
constexpr float kGlyphStroke = 1.3f;

struct Words {
    const char* one;
    const char* many;
    const char* heading;
};
Words wordsOf(ThingKind kind) {
    switch (kind) {
    case ThingKind::cards:
        return {"card", "cards", "Cards"};
    case ThingKind::clips:
        return {"clip", "clips", "Clips"};
    case ThingKind::bars:
        return {"bar range", "bar ranges", "Bars"};
    case ThingKind::tracks:
        return {"track", "tracks", "Tracks"};
    case ThingKind::notes:
        return {"note pick", "note picks", "Notes"};
    case ThingKind::automation:
        return {"automation pick", "automation picks", "Automation"};
    case ThingKind::sections:
        return {"section", "sections", "Sections"};
    case ThingKind::marker:
        return {"marker", "markers", "Markers"};
    case ThingKind::control:
    case ThingKind::pinned:
        return {"control", "controls", "Controls"};
    case ThingKind::point:
        return {"point", "points", "Points"};
    case ThingKind::preset:
        return {"preset", "presets", "Presets"};
    case ThingKind::sample:
        return {"sample", "samples", "Samples"};
    case ThingKind::project:
        return {"project", "projects", "Project"};
    }
    return {"thing", "things", "Things"};
}

juce::Colour colourOf(ThingKind kind, const synth::theme::Colors& c) {
    switch (kind) {
    case ThingKind::cards:
        return c.hueViolet;
    case ThingKind::clips:
    case ThingKind::bars:
    case ThingKind::notes:
        return c.hueGreen;
    case ThingKind::tracks:
    case ThingKind::sections:
    case ThingKind::marker:
        return c.hueAmber;
    case ThingKind::control:
    case ThingKind::pinned:
    case ThingKind::automation:
        return c.hueRose;
    case ThingKind::preset:
    case ThingKind::sample:
    case ThingKind::project:
    case ThingKind::point:
        return c.accent2;
    }
    return c.textPrimary;
}

// Drawn on a 12 x 12 grid and scaled into the chip's glyph box.
juce::Path glyphOf(ThingKind kind) {
    juce::Path p;
    const auto line = [&p](float x1, float y1, float x2, float y2) {
        p.startNewSubPath(x1, y1);
        p.lineTo(x2, y2);
    };
    switch (kind) {
    case ThingKind::cards:
        p.addRoundedRectangle(1.5f, 2.0f, 9.0f, 8.0f, 1.5f);
        line(1.5f, 4.8f, 10.5f, 4.8f);
        break;
    case ThingKind::clips:
    case ThingKind::bars:
    case ThingKind::notes:
        p.addRoundedRectangle(1.5f, 3.0f, 9.0f, 6.0f, 1.0f);
        line(3.5f, 5.0f, 3.5f, 7.0f);
        line(6.0f, 4.5f, 6.0f, 7.5f);
        line(8.5f, 5.0f, 8.5f, 7.0f);
        break;
    case ThingKind::tracks:
    case ThingKind::sections:
    case ThingKind::marker:
        line(1.5f, 3.0f, 10.5f, 3.0f);
        line(1.5f, 6.0f, 10.5f, 6.0f);
        line(1.5f, 9.0f, 7.5f, 9.0f);
        break;
    case ThingKind::control:
    case ThingKind::pinned:
    case ThingKind::automation:
        p.addEllipse(1.8f, 1.8f, 8.4f, 8.4f);
        line(6.0f, 6.0f, 8.2f, 3.8f);
        break;
    case ThingKind::preset:
    case ThingKind::sample:
    case ThingKind::project:
    case ThingKind::point:
        p.startNewSubPath(3.0f, 1.8f);
        p.lineTo(9.0f, 1.8f);
        p.lineTo(9.0f, 10.2f);
        p.lineTo(6.0f, 8.0f);
        p.lineTo(3.0f, 10.2f);
        p.closeSubPath();
        break;
    }
    return p;
}
} // namespace

ThingKind groupKind(ThingKind kind) { return kind == ThingKind::control ? ThingKind::pinned : kind; }

std::vector<Group> group(const std::vector<Part>& parts, const std::vector<Source>& from) {
    std::vector<Group> pins, others;
    for (size_t i = 0; i < parts.size() && i < from.size(); ++i) {
        const auto kind = groupKind(parts[i].kind);
        if (from[i] != Source::pin) {
            others.push_back({from[i], kind, {i}});
            continue;
        }
        auto at = pins.begin();
        while (at != pins.end() && (int)at->kind < (int)kind)
            ++at;
        if (at == pins.end() || at->kind != kind)
            at = pins.insert(at, {Source::pin, kind, {}});
        at->members.push_back(i);
    }
    pins.insert(pins.end(), others.begin(), others.end());
    return pins;
}

std::vector<Part> itemsOf(const Part& part) { return part.items.empty() ? std::vector<Part>{part} : part.items; }

juce::String itemName(const Part& part) { return part.kind == ThingKind::project ? "Whole project" : part.full; }

juce::String countText(ThingKind kind, int count) {
    const auto words = wordsOf(kind);
    return juce::String(count) + " " + (count == 1 ? words.one : words.many);
}

juce::String heading(ThingKind kind) { return wordsOf(kind).heading; }

void paintMark(juce::Graphics& g, ThingKind kind, juce::Rectangle<float> box, const synth::theme::Colors& colours) {
    auto path = glyphOf(kind);
    path.applyTransform(juce::AffineTransform::scale(box.getWidth() / 12.0f, box.getHeight() / 12.0f)
                            .translated(box.getX(), box.getY()));
    g.setColour(colourOf(kind, colours));
    g.strokePath(path, juce::PathStrokeType(kGlyphStroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

} // namespace synth::chipgroups
