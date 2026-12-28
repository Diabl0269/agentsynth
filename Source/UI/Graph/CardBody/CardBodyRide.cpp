// CardBodyRide.cpp -- a card whose width is gliding (CardHeightGlide) keeps its body laid out at the final width; the
// parts that stand on the right edge are moved by the distance that edge still has to travel, so they never leave the
// drawn card or jump ahead of it. docs/layout/animation.md, "Macros count".
#include "CardBody.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <set>

namespace synth {

void CardBody::rideRightEdge(int dx) const {
    const int delta = dx - rideDx_;
    if (delta == 0)
        return;
    rideDx_ = dx;
    std::set<juce::Component*> moved; // an item two looks share is listed twice, and moves once
    const auto move = [&](juce::Component* part) {
        if (part != nullptr && moved.insert(part).second)
            part->setTopLeftPosition(part->getX() + delta, part->getY());
    };
    for (const auto& section : plan_.sections) {
        if (!section.outLane && !section.mode)
            continue;
        for (auto* part : {section.divider, section.header, section.titleRule})
            move(part);
        for (int index : section.items) {
            const auto& item = plan_.items[(size_t)index];
            if (section.mode && plan_.isModeSelector(index)) { // on the left: it gives up width instead
                for (auto* part : {item.widget, item.label})
                    if (part != nullptr && moved.insert(part).second)
                        part->setSize(part->getWidth() + delta, part->getHeight());
                continue;
            }
            move(item.widget);
            move(item.label);
        }
    }
}

} // namespace synth
