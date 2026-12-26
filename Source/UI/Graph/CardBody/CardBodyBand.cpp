// CardBodyBand.cpp -- the knobs a folded module's face shows between its port names (CardBodyItem::inBand): the macro's
// own first ones, side by side on one line above the body. docs/layout/macro-cards.md#the-header.

#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyCells.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLayoutWalk.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include <algorithm>

namespace synth {

namespace {

constexpr int kBandGap = 6; // between two of them

std::vector<cardcells::Cell> bandCells(const CardBodyPlan& plan) {
    std::vector<cardcells::Cell> cells;
    for (const auto& section : plan.sections)
        for (int index : section.items)
            if (const auto& item = plan.items[(size_t)index]; item.inBand)
                cells.push_back({index, item.kind, -1});
    return cells;
}

} // namespace

// A section whose every control stands in the band draws nothing of its own, its title included.
void markFaceBand(CardBodyPlan& plan, int knobs) {
    for (auto& section : plan.sections) {
        if (section.footer)
            continue;
        for (int index : section.items) {
            auto& item = plan.items[(size_t)index];
            if (knobs <= 0 || item.kind != CardBodyItem::Kind::Knob || !item.shown || item.consumed ||
                item.swapGroup >= 0 || item.param == nullptr || macroIndexOf(item.param->paramID) < 0)
                continue;
            item.inBand = true;
            --knobs;
        }
        section.inBand = !section.items.empty() && std::all_of(section.items.begin(), section.items.end(),
                                                               [&](int i) { return plan.items[(size_t)i].inBand; });
        if (section.inBand)
            section.title.reset();
    }
}

int faceBandHeight(const CardBodyPlan& plan) {
    int height = 0;
    for (const auto& cell : bandCells(plan))
        height = std::max(height, cardcells::standaloneCellSize(plan, cell).y);
    return height;
}

void layoutFaceBand(const CardBodyPlan& plan, juce::Rectangle<int> area, const cardbody::BodyGeometry& g) {
    const auto cells = bandCells(plan);
    if (cells.empty())
        return;
    const int count = (int)cells.size();
    const int share = (area.getWidth() - (count - 1) * kBandGap) / count;
    std::vector<juce::Point<int>> sizes;
    int total = (count - 1) * kBandGap;
    for (const auto& cell : cells) {
        auto size = cardcells::standaloneCellSize(plan, cell);
        size.x = std::min(size.x, share); // a long name is cut rather than run over a port's
        total += size.x;
        sizes.push_back(size);
    }
    int x = area.getX() + (area.getWidth() - total) / 2;
    for (size_t i = 0; i < cells.size(); ++i) {
        cardcells::placeStandaloneCell(plan, nullptr, cells[i], {x, area.getY(), sizes[i].x, sizes[i].y}, g);
        x += sizes[i].x + kBandGap;
    }
}

int CardBody::bandHeight() const { return faceBandHeight(plan_); }

void CardBody::layoutBand(juce::Rectangle<int> area, const cardbody::BodyGeometry& g) const {
    layoutFaceBand(plan_, area, g);
}

} // namespace synth
