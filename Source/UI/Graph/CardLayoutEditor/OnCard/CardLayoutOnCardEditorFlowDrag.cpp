// CardLayoutOnCardEditorFlowDrag.cpp -- moving a control of a macro's face whose groups arrange themselves
// (CardRowFlow): it takes a place among the controls, never a spot of its own. A drag shows the card as the release
// would lay it out, the controls, titles and the card's edge gliding there; an arrow moves it one place, across into
// the next group at the end of its own. docs/macros/custom-module-design.md.
#include "CardLayoutOnCardEditor.h"
#include "OnCardAddControlModel.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include <algorithm>
#include <limits>

namespace synth::ui {

namespace {

/** The keys that move with `key`: the controls it trades places with and the Sync button in their caption. */
juce::StringArray unitOf(const CardBodyPlan& plan, const juce::String& key) {
    juce::StringArray keys{key};
    std::vector<int> members;
    const auto own = std::find_if(plan.items.begin(), plan.items.end(),
                                  [&key](const auto& item) { return item.param != nullptr && item.key() == key; });
    if (own == plan.items.end())
        return keys;
    for (int i = 0; i < (int)plan.items.size(); ++i)
        if (i == (int)(own - plan.items.begin()) ||
            (own->swapGroup >= 0 && plan.items[(size_t)i].swapGroup == own->swapGroup)) {
            members.push_back(i);
            keys.addIfNotAlreadyThere(plan.items[(size_t)i].key());
        }
    for (const auto& item : plan.items)
        if (item.isLaneSync(plan) && std::any_of(item.syncHosts.begin(), item.syncHosts.end(), [&members](int host) {
                return std::find(members.begin(), members.end(), host) != members.end();
            }))
            keys.addIfNotAlreadyThere(item.key());
    return keys;
}

/** `lists` with every entry of `unit` taken out and put into `target`, before the first entry of `before` (at the end
 *  when that is empty). */
template <typename Item, typename KeyOf>
void moveUnit(std::vector<std::vector<Item>>& lists, const juce::StringArray& unit, int target,
              const juce::StringArray& before, const KeyOf& keyOf) {
    std::vector<Item> moving;
    for (auto& list : lists)
        std::erase_if(list, [&](const Item& item) {
            if (!unit.contains(keyOf(item)))
                return false;
            moving.push_back(item);
            return true;
        });
    auto& into = lists[(size_t)target];
    const auto at =
        std::find_if(into.begin(), into.end(), [&](const Item& item) { return before.contains(keyOf(item)); });
    into.insert(at, moving.begin(), moving.end());
}

int distanceTo(juce::Rectangle<int> area, juce::Point<int> point) {
    return area.getConstrainedPoint(point).getDistanceFrom(point);
}

} // namespace

bool CardLayoutOnCardEditor::isFlowSection(int section) const {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    return body != nullptr && section >= 0 && section < (int)body->getPlan().sections.size() &&
           body->getPlan().sections[(size_t)section].flows();
}

// The group's part of the card at rest, its title included. During a drag that is where it stood at the press, so a
// column that moves as another makes room never moves the target.
juce::Rectangle<int> CardLayoutOnCardEditor::flowAreaOf(int section) const {
    const auto& s = surface()->getCardBody()->getPlan().sections[(size_t)section];
    const int top = s.cellTop - (s.hasHeader() ? cardbody::kSectionHeaderHeight : 0);
    juce::Rectangle<int> across;
    if (const auto stood = drag_.keyBaseline.find(kRowTitleKey + s.id); stood != drag_.keyBaseline.end())
        across = stood->second;
    else if (s.hasHeader() && s.header != nullptr)
        across = s.header->getBounds();
    else {
        const auto g = surface()->bodyGeometry();
        across = {g.contentX, top, g.contentW, 1};
    }
    return {across.getX(), top, across.getWidth(), std::max(0, s.cellBottom - top)};
}

// The group nearest the pointer, and the place there by reading order: the controls on the lines above it and those
// left of it on its own line come before.
CardLayoutOnCardEditor::FlowSpot CardLayoutOnCardEditor::flowSpotAt(juce::Point<int> pointer) const {
    const auto& sections = surface()->getCardBody()->getPlan().sections;
    FlowSpot spot;
    int nearest = std::numeric_limits<int>::max();
    for (int i = 0; i < (int)sections.size(); ++i)
        if (sections[(size_t)i].flows() && sections[(size_t)i].visible && !sections[(size_t)i].inBand)
            if (const int d = distanceTo(flowAreaOf(i), pointer); d < nearest) {
                nearest = d;
                spot.section = i;
            }
    spot.slot = 0;
    for (int i : cellsOfSection(spot.section))
        if (i != drag_.cell) {
            const auto& stood = drag_.baseline[(size_t)i];
            const bool lineAbove = stood.getBottom() <= pointer.y;
            const bool sameLine = !lineAbove && stood.getY() <= pointer.y;
            spot.slot += lineAbove || (sameLine && stood.getCentreX() < pointer.x) ? 1 : 0;
        }
    return spot;
}

// Where `key` stands now, counted as flowSpotAt counts.
CardLayoutOnCardEditor::FlowSpot CardLayoutOnCardEditor::flowSpotOf(int cell) const {
    const auto cells = cellsOfSection(cells_[(size_t)cell].section);
    return {cells_[(size_t)cell].section, (int)(std::find(cells.begin(), cells.end(), cell) - cells.begin())};
}

juce::StringArray CardLayoutOnCardEditor::flowNeighbourAfter(int cell, FlowSpot spot) const {
    auto others = cellsOfSection(spot.section);
    std::erase(others, cell);
    return spot.slot < (int)others.size()
               ? unitOf(surface()->getCardBody()->getPlan(), cells_[(size_t)others[(size_t)spot.slot]].key)
               : juce::StringArray();
}

// The layout with the control at `spot`. A group with a title keeps it when its last control leaves, as every group
// does; one without goes.
std::optional<CardLayout> CardLayoutOnCardEditor::withFlowMove(int cell, FlowSpot spot) const {
    if (cell < 0 || spot.section < 0 || spot == flowSpotOf(cell))
        return std::nullopt;
    auto layout = source_->currentLayout();
    const int target = layoutSectionIndexOfPlan(layout, spot.section);
    if (target < 0)
        return std::nullopt;
    std::vector<std::vector<CardItem>> lists;
    for (auto& section : layout.sections)
        lists.push_back(std::move(section.items));
    moveUnit(lists, unitOf(surface()->getCardBody()->getPlan(), cells_[(size_t)cell].key), target,
             flowNeighbourAfter(cell, spot), [](const CardItem& item) {
                 const auto* param = std::get_if<CardParamItem>(&item);
                 return param != nullptr ? param->paramId : juce::String();
             });
    for (size_t i = 0; i < lists.size(); ++i)
        layout.sections[i].items = std::move(lists[i]);
    std::erase_if(layout.sections, [](const CardSection& section) {
        return section.flow != CardRowFlow::Packed && section.items.empty() && !section.title.has_value();
    });
    return layout;
}

// The card laid out for real with the control at `spot`, read and put back: the release draws the same.
CardLayoutOnCardEditor::CardShape CardLayoutOnCardEditor::shapeWithFlowMove(int cell, FlowSpot spot) {
    auto* body = surface()->getCardBody();
    const auto& plan = body->getPlan();
    std::vector<std::vector<int>> lists;
    for (const auto& section : plan.sections)
        lists.push_back(section.items);
    moveUnit(lists, unitOf(plan, cells_[(size_t)cell].key), spot.section, flowNeighbourAfter(cell, spot),
             [&plan](int item) { return plan.items[(size_t)item].key(); });
    holdCard();
    const int width = cardRest_.getWidth();
    body->swapSectionItems(lists);
    return readLaidOut([this, width] { surface()->layOutAtWidth(width); },
                       [body, &lists] { body->swapSectionItems(lists); });
}

// The control follows the pointer over the card; the others show the card with it in the place it would take.
void CardLayoutOnCardEditor::dragFlowTo(juce::Point<int> pointer) {
    const int cell = drag_.cell;
    const auto spot = flowSpotAt(pointer);
    if (spot.section < 0)
        return;
    drag_.target = spot.section;
    dropSection_ = spot.section != cells_[(size_t)cell].section ? spot.section : -1;
    if (!(spot == drag_.flow)) {
        if (spot == flowSpotOf(cell)) {
            restoreBaseline();
            drag_.droppedRect = drag_.startRect;
        } else {
            const auto shape = shapeWithFlowMove(cell, spot);
            const auto boundsOf = [&shape](const juce::Component* component) {
                for (const auto& part : shape.parts)
                    if (component != nullptr && part.component == component)
                        return part.bounds;
                return juce::Rectangle<int>();
            };
            for (const auto& to : shape.cells)
                if (const int i = indexOfCell(to.key); i == cell)
                    drag_.droppedRect = to.rect;
                else if (i >= 0)
                    glideNeighbourTo(i, to.rect);
            for (const auto& [key, stood] : drag_.keyBaseline)
                glideKeyTo(key, key == kCardKey ? shape.card : boundsOf(chromeComponentOf(key)));
        }
        drag_.flow = spot;
    }
    const auto area = cardArea();
    auto at = drag_.startRect.withPosition(pointer - drag_.pressOffset);
    moveCellTo(cell, at.constrainedWithin(area.withHeight(std::max(area.getHeight(), at.getHeight()))));
}

// ONE write; everything glides on from where the drag drew it.
void CardLayoutOnCardEditor::commitFlowMove(int cell, const CardLayout& layout, FlowSpot spot) {
    const auto caption = cells_[(size_t)cell].caption;
    const auto group = slotNameFor(spot.section);
    writeLayout(layout);
    announce(caption + " moved to " + group + ", place " + juce::String(spot.slot + 1));
}

// An arrow: one place earlier (left, up) or later (right, down); past the end of its group, into the next one.
void CardLayoutOnCardEditor::moveFlowByKey(const juce::String& key, int direction) {
    flushNudge();
    const int cell = indexOfCell(key);
    if (cell < 0 || closed_ || source_ == nullptr)
        return;
    auto spot = flowSpotOf(cell);
    const int others = (int)cellsOfSection(spot.section).size() - 1;
    spot.slot += direction;
    if (spot.slot < 0 || spot.slot > others) {
        const int count = sectionCount();
        const auto& sections = surface()->getCardBody()->getPlan().sections;
        int next = spot.section + direction;
        while (next >= 0 && next < count &&
               !(sections[(size_t)next].flows() && sections[(size_t)next].visible && !sections[(size_t)next].inBand))
            next += direction;
        if (next < 0 || next >= count)
            return announce(cells_[(size_t)cell].caption + " is already " + (direction < 0 ? "first" : "last"));
        spot = {next, direction < 0 ? (int)cellsOfSection(next).size() : 0};
    }
    if (const auto moved = withFlowMove(cell, spot))
        commitFlowMove(cell, *moved, spot);
}

} // namespace synth::ui
