// OnCardCells.cpp -- reading the on-card editor's cells off a card's plan and writing their free
// positions into a layout.
#include "OnCardCells.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneTitle.h"
#include "UI/Graph/CardBody/CardBodyLayoutWalk.h"
#include "UI/Graph/CardWidgets/NoteLengthKnob.h"
#include "UI/Layout/UIAnimation.h"
#include <algorithm>
#include <map>
#include <utility>

namespace synth::ui {

namespace {

// The members of the cell that starts at `section.items[from]`: one item, or a run of one swap group.
std::vector<int> membersAt(const CardBodyPlan& plan, const CardBodyPlan::Section& section, size_t from) {
    const int group = plan.items[(size_t)section.items[from]].swapGroup;
    std::vector<int> members{section.items[from]};
    for (size_t i = from + 1; group >= 0 && i < section.items.size(); ++i) {
        if (plan.items[(size_t)section.items[i]].swapGroup != group)
            break;
        members.push_back(section.items[i]);
    }
    return members;
}

// A cell for `members`, or nothing when no member is drawn on the card now (a view, an empty swap cell). The
// cell is the box the card gives its kind, not just the widget in it: a position written for the cell puts that
// box there and centres the widget in it, so a narrower widget (a fader) must not be taken for the whole box.
// A footer, tab or mode-row cell never moves; a lane cell moves only to another lane slot. Each is laid out by its own
// row or lane, not centred in a box: widening it would push its outline off the card's edge.
bool makeCell(const CardBodyPlan& plan, int sectionIndex, const std::vector<int>& members,
              const cardbody::BodyGeometry& geometry, bool widen, OnCardCell& cell) {
    const auto& section = plan.sections[(size_t)sectionIndex];
    cell = {}; // a cell rebuilt narrower starts clean
    cell.band = plan.items[(size_t)members.front()].inBand;
    cell.panelOnly = section.footer || section.tabGroup >= 0 || section.mode || cell.band;
    cell.lane = section.lane && !cell.panelOnly;
    const CardBodyItem* shown = nullptr;
    for (int member : members) {
        const auto& item = plan.items[(size_t)member];
        if (item.param != nullptr)
            cell.paramIds.push_back(item.key());
        if (shown == nullptr && item.shown && item.param != nullptr && item.widget != nullptr &&
            item.widget->isVisible())
            shown = &item;
    }
    if (shown == nullptr)
        return false;
    auto rect = shown->widget->getBounds();
    if (shown->label != nullptr && shown->label->isVisible())
        rect = rect.getUnion(shown->label->getBounds());
    const auto box = cardBodyCellSize(*shown, section.columns, geometry);
    const int widgetWidth = rect.getWidth();
    if (widen && !cell.panelOnly && !cell.lane && !shown->pill && box.x > widgetWidth)
        rect = rect.withX(rect.getX() - (box.x - widgetWidth) / 2).withWidth(box.x);
    // A length knob's cell holds the room its S | T | D picker takes, shown or not, as the card's layout does.
    const int feelRoom = cardBodyFeelRoom(plan, plan.items[(size_t)members.front()].swapGroup, members.front());
    rect.setHeight(rect.getHeight() + feelRoom);
    cell.key = shown->key();
    cell.caption = shown->captionText();
    cell.section = sectionIndex;
    cell.rect = rect;
    cell.widget = shown->widget;
    cell.widgetRel = shown->widget->getBounds().translated(-rect.getX(), -rect.getY());
    cell.widgetInk = widgetInkRect(*shown->widget).translated((float)-rect.getX(), (float)-rect.getY());
    // A lane's Sync button sits at the end of its host's caption and takes no cell of its own: its pill belongs in the
    // host's outline, so the outline holds it with the same gap as the rest. One on the lane's title is no cell's.
    const int onTitle = cardbody::laneTitleSyncOf(plan, sectionIndex);
    for (int index = 0; index < (int)plan.items.size(); ++index) {
        const auto& item = plan.items[(size_t)index];
        if (index == onTitle || !item.isLaneSync(plan) || item.widget == nullptr || !item.widget->isVisible())
            continue;
        const bool hosted = std::any_of(item.syncHosts.begin(), item.syncHosts.end(), [&](int host) {
            return std::find(members.begin(), members.end(), host) != members.end();
        });
        if (!hosted)
            continue;
        cell.riders.push_back({item.widget, item.widget->getBounds().translated(-rect.getX(), -rect.getY())});
        const auto ink = widgetInkRect(*item.widget).translated((float)-rect.getX(), (float)-rect.getY());
        if (!ink.isEmpty())
            cell.widgetInk = cell.widgetInk.isEmpty() ? ink : cell.widgetInk.getUnion(ink);
    }
    if (auto* knob = dynamic_cast<NoteLengthKnob*>(shown->widget); knob != nullptr && knob->getPicker().isVisible()) {
        auto& picker = knob->getPicker();
        cell.riders.push_back({&picker, picker.getBounds().translated(-rect.getX(), -rect.getY())});
        const auto ink = widgetInkRect(picker).translated((float)-rect.getX(), (float)-rect.getY());
        if (!ink.isEmpty())
            cell.widgetInk = cell.widgetInk.isEmpty() ? ink : cell.widgetInk.getUnion(ink);
    }
    if (shown->label != nullptr && shown->label->isVisible()) {
        cell.label = shown->label;
        cell.labelRel = shown->label->getBounds().translated(-rect.getX(), -rect.getY());
        if (auto* caption = dynamic_cast<juce::Label*>(shown->label); caption != nullptr)
            cell.captionText = captionTextRect(*caption).translated((float)-rect.getX(), (float)-rect.getY());
    }
    return true;
}

} // namespace

// The outlines of the very glyphs Label::paint draws (the same fitted-text arrangement), so the rectangle is the real
// ink: the font's line box is taller than its letters and would leave a gap the outline never needed.
juce::Rectangle<float> captionTextRect(juce::Label& label) {
    const auto font = label.getLookAndFeel().getLabelFont(label);
    const auto area = label.getBorderSize().subtractedFrom(label.getLocalBounds()).toFloat();
    juce::GlyphArrangement glyphs;
    glyphs.addFittedText(font, label.getText(), area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                         label.getJustificationType(), std::max(1, (int)(area.getHeight() / font.getHeight())),
                         label.getMinimumHorizontalScale());
    juce::Path ink;
    glyphs.createPath(ink);
    return ink.getBounds().translated((float)label.getX(), (float)label.getY());
}

// Painted at 2x so a hairline tick counts; a pixel counts once it is a tenth opaque (fainter is anti-aliasing).
juce::Rectangle<float> widgetInkRect(juce::Component& widget) {
    if (widget.getWidth() <= 0 || widget.getHeight() <= 0)
        return {};
    if (widget.isOpaque())
        return widget.getBounds().toFloat();
    constexpr int scale = 2;
    juce::Image image(juce::Image::ARGB, widget.getWidth() * scale, widget.getHeight() * scale, true,
                      juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        g.addTransform(juce::AffineTransform::scale((float)scale));
        widget.paintEntireComponent(g, true);
    }
    const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
    int left = image.getWidth(), top = image.getHeight(), right = -1, bottom = -1;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            if (pixels.getPixelColour(x, y).getAlpha() >= 26) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
    if (right < 0)
        return {};
    return juce::Rectangle<float>((float)left, (float)top, (float)(right + 1 - left), (float)(bottom + 1 - top)) /
               (float)scale +
           widget.getPosition().toFloat();
}

std::vector<OnCardCell> collectCells(const OnCardSurface& card, bool syncLooks) {
    std::vector<OnCardCell> cells;
    std::vector<std::pair<int, std::vector<int>>> sources; // each cell's section and members, to rebuild it narrower
    const auto* body = card.getCardBody();
    if (body == nullptr)
        return cells;
    const auto& plan = body->getPlan();
    const auto g = card.bodyGeometry();
    for (int s = 0; s < (int)plan.sections.size(); ++s) {
        const auto& section = plan.sections[(size_t)s];
        if (!section.visible)
            continue;
        for (size_t i = 0; i < section.items.size();) {
            const auto members = membersAt(plan, section, i);
            i += members.size();
            // A lane's Sync button has no outline of its own: it sits in its host's caption, inside the host's outline
            // (makeCell), and a second outline hugging its pill would cross the host's. The ADSR's tempoSync is the
            // exception: its outline passes the mouse to the switch (CardLayoutOnCardEditor::reconcileOutlines), on a
            // card with Time and Tempo looks (`syncLooks`).
            const auto& first = plan.items[(size_t)members.front()];
            if (first.isLaneSync(plan) && !(syncLooks && first.param != nullptr && first.param->paramID == "tempoSync"))
                continue;
            OnCardCell cell;
            if (plan.items[(size_t)members.front()].kind != CardBodyItem::Kind::View &&
                makeCell(plan, s, members, g, true, cell)) {
                cells.push_back(std::move(cell));
                sources.emplace_back(s, members);
            }
        }
    }
    // A cell takes the whole box its card gives it unless that runs into another cell (the Sequencer's knobs sit closer
    // together than the box is wide): then it is the widget and caption alone.
    for (size_t i = 0; i < cells.size(); ++i) {
        const bool runsIntoAnother = std::any_of(cells.begin(), cells.end(), [&](const OnCardCell& other) {
            return &other != &cells[i] && other.rect.intersects(cells[i].rect);
        });
        if (runsIntoAnother)
            makeCell(plan, sources[i].first, sources[i].second, g, false, cells[i]);
    }
    return cells;
}

std::vector<OnCardView> collectViews(const OnCardSurface& card, int section) {
    std::vector<OnCardView> views;
    const auto* body = card.getCardBody();
    if (body == nullptr)
        return views;
    const auto& plan = body->getPlan();
    for (int index : plan.sections[(size_t)section].items) {
        const auto& item = plan.items[(size_t)index];
        if (item.kind == CardBodyItem::Kind::View && item.widget != nullptr && item.widget->isVisible())
            views.push_back({item.view, item.widget->getBounds()});
    }
    return views;
}

oncard::Limits limitsFor(const synth::CardBody& body, int section, const cardbody::BodyGeometry& g) {
    return {g.contentX, g.contentX + g.contentW, body.getPlan().sections[(size_t)section].cellTop};
}

juce::Rectangle<int> rectDrawnAs(const OnCardCell& cell, const OnCardCell& drawn) {
    if (cell.rect.getWidth() == drawn.rect.getWidth() && cell.rect.getHeight() == drawn.rect.getHeight())
        return drawn.rect;
    const int wider = drawn.widgetRel.getWidth() - cell.widgetRel.getWidth();
    const auto at = drawn.rect.getPosition() + drawn.widgetRel.getPosition() - cell.widgetRel.getPosition();
    const int height = cell.rect.getHeight() + drawn.widgetRel.getHeight() - cell.widgetRel.getHeight();
    // Only a widget as wide as its cell is stretched with it (moveCellTo); any other keeps its middle where it was.
    if (cell.widgetRel.getWidth() >= cell.rect.getWidth())
        return {at.x, at.y, cell.rect.getWidth() + wider, height};
    return {at.x + wider / 2, at.y, cell.rect.getWidth(), height};
}

OnCardCell cellBetween(const OnCardCell& from, const OnCardCell& to, float t) {
    auto cell = from;
    cell.rect = AnimationDriver::lerpBounds(from.rect, to.rect, t);
    const auto onCard = [](auto rel, const OnCardCell& of) {
        return rel.translated((decltype(rel.getX()))of.rect.getX(), (decltype(rel.getX()))of.rect.getY());
    };
    const auto part = [&](juce::Rectangle<int> a, juce::Rectangle<int> b) {
        return AnimationDriver::lerpBounds(onCard(a, from), onCard(b, to), t) - cell.rect.getPosition();
    };
    const auto ink = [&](juce::Rectangle<float> a, juce::Rectangle<float> b) {
        if (a.isEmpty() || b.isEmpty())
            return a;
        const auto start = onCard(a, from), end = onCard(b, to);
        const auto mix = [t](float x, float y) { return x + (y - x) * t; };
        return juce::Rectangle<float>(mix(start.getX(), end.getX()), mix(start.getY(), end.getY()),
                                      mix(start.getWidth(), end.getWidth()), mix(start.getHeight(), end.getHeight())) -
               cell.rect.getPosition().toFloat();
    };
    cell.widgetRel = part(from.widgetRel, to.widgetRel);
    cell.widgetInk = ink(from.widgetInk, to.widgetInk);
    if (from.label != nullptr && to.label != nullptr) {
        cell.labelRel = part(from.labelRel, to.labelRel);
        cell.captionText = ink(from.captionText, to.captionText);
    }
    for (auto& rider : cell.riders)
        for (const auto& target : to.riders)
            if (target.comp == rider.comp)
                rider.rel = part(rider.rel, target.rel);
    return cell;
}

void placeCell(const OnCardCell& cell, juce::Point<int> topLeft) {
    if (cell.widget != nullptr)
        cell.widget->setBounds(cell.widgetRel.translated(topLeft.x, topLeft.y));
    if (cell.label != nullptr)
        cell.label->setBounds(cell.labelRel.translated(topLeft.x, topLeft.y));
    for (const auto& rider : cell.riders)
        if (rider.comp != nullptr)
            rider.comp->setBounds(rider.rel.translated(topLeft.x, topLeft.y));
}

std::vector<juce::Component*> OnCardCell::parts() const {
    std::vector<juce::Component*> out;
    for (auto* part : {widget.getComponent(), label.getComponent()})
        if (part != nullptr)
            out.push_back(part);
    for (const auto& rider : riders)
        if (rider.comp != nullptr)
            out.push_back(rider.comp.getComponent());
    return out;
}

juce::Rectangle<int> OnCardCell::drawnRect() const {
    auto area = rect;
    for (const auto& rider : riders)
        area = area.getUnion(rider.rel.translated(rect.getX(), rect.getY()));
    return area;
}

CardLayout withCellPositions(CardLayout layout, const std::vector<OnCardCell>& cells,
                             const std::vector<OnCardView>& views, int contentX, int top) {
    struct Placed {
        juce::Point<int> at;
        int planSection;
    };
    std::map<juce::String, Placed> positions;
    for (const auto& cell : cells)
        for (const auto& id : cell.paramIds)
            positions[id] = {{cell.rect.getX() - contentX, cell.rect.getY() - top}, cell.section};
    int planSection = 0; // the footer comes last in the plan whatever its place in the layout
    for (auto& section : layout.sections) {
        const int thisSection = section.id == CardSection::kFooterId ? -1 : planSection++;
        for (auto& item : section.items)
            if (auto* param = std::get_if<CardParamItem>(&item)) {
                // A parameter named in two looks of a card (the ADSR's Sustain) has a place in each; only the
                // look the cell was dragged in is written.
                if (const auto found = positions.find(param->paramId);
                    found != positions.end() &&
                    (found->second.planSection < 0 || found->second.planSection == thisSection))
                    param->at = found->second.at;
            } else if (auto* view = std::get_if<CardViewItem>(&item)) {
                for (const auto& shown : views)
                    if (shown.view == view->view)
                        view->at = juce::Point<int>(shown.rect.getX() - contentX, shown.rect.getY() - top);
            }
    }
    return layout;
}

std::optional<CardLayout> repackedAfterResize(const OnCardSurface& card, const std::vector<OnCardCell>& cells,
                                              CardLayout layout, const juce::String& key, juce::Rectangle<int> before) {
    const auto* body = card.getCardBody();
    const auto resized = std::find_if(cells.begin(), cells.end(), [&key](const OnCardCell& c) { return c.key == key; });
    if (body == nullptr || resized == cells.end() ||
        (resized->rect.getWidth() == before.getWidth() && resized->rect.getHeight() == before.getHeight()))
        return std::nullopt;
    const int section = resized->section;
    const auto& planSection = body->getPlan().sections[(size_t)section];
    if (!planSection.freeform)
        return std::nullopt;
    std::vector<OnCardCell> row;
    std::vector<juce::Rectangle<int>> rects;
    size_t changed = 0;
    for (const auto& c : cells) {
        if (c.section != section)
            continue;
        if (c.key == key)
            changed = row.size();
        row.push_back(c);
        rects.push_back(c.rect);
    }
    const auto g = card.bodyGeometry();
    const auto packed = oncard::repackRow(rects, changed, before, limitsFor(*body, section, g));
    if (packed == rects)
        return std::nullopt;
    for (size_t k = 0; k < row.size(); ++k)
        row[k].rect = packed[k];
    return withCellPositions(std::move(layout), row, collectViews(card, section), g.contentX, planSection.cellTop);
}

} // namespace synth::ui
