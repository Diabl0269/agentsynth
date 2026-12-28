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
    coverUnderLane();
}

void CardBody::uncoverRidden() const {
    for (auto& [part, alpha] : covered_)
        if (part != nullptr)
            part->setAlpha(alpha);
    covered_.clear();
}

void CardBody::coverUnderLane() const {
    uncoverRidden();
    if (rideDx_ == 0)
        return;
    std::vector<juce::Rectangle<int>> lane;
    for (const auto& section : plan_.sections)
        if (section.outLane)
            for (int index : section.items)
                for (auto* part : {plan_.items[(size_t)index].widget, plan_.items[(size_t)index].label})
                    if (part != nullptr && part->isVisible())
                        lane.push_back(part->getBounds());
    for (const auto& section : plan_.sections) {
        if (section.outLane || section.mode)
            continue;
        for (int index : section.items) {
            const auto& item = plan_.items[(size_t)index];
            for (auto* part : {item.widget, item.label}) {
                if (part == nullptr || !part->isVisible() || part->getWidth() <= 0)
                    continue;
                int covered = 0;
                for (const auto& box : lane)
                    if (box.getY() < part->getBottom() && box.getBottom() > part->getY())
                        covered = juce::jmax(covered, part->getRight() - box.getX());
                if (covered <= 0)
                    continue;
                covered_.emplace_back(part, part->getAlpha());
                const float clear = 1.0f - 2.0f * (float)covered / (float)part->getWidth();
                part->setAlpha(part->getAlpha() * juce::jlimit(0.0f, 1.0f, clear));
            }
        }
    }
}

} // namespace synth
