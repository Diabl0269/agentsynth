// CardBodyTabs.cpp -- a card body's tab strips: one per run of `presentation: tab` sections, drawn as the
// joined-segment switch (one Tab stop, Left/Right/Home/End to switch, the accent focus ring, a group of
// titled radio buttons to a screen reader). Selecting a tab shows that section's widgets, hides the
// other tabs' and re-lays the card out; the group is as tall as its tallest tab, so the card never
// resizes. The selected tab lives on the card only: a rebuilt card opens on its first tab.
// docs/layout/module-card-layout.md#rendering.
#include "CardBody.h"
#include "UI/Graph/CardBody/CardBodyHost.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/ParkedDotMetrics.h"
#include <algorithm>

namespace synth {

namespace {

constexpr const char* kTabStripTitle = "Control tabs";
// While a parked cable's dot stands on a tab, its title stays this far from the tab's right edge (the dot's margin
// and diameter, then a gap); with no dot the title rests centred.
constexpr int kTitleGapBeforeDot = 6;
constexpr const char* kTabStripTooltip = "Pages of this card's controls: Left and Right switch between them";

} // namespace

// Created after every parameter widget and section header, so the controls' child and
// screen-reader order stays the declaration order; Tab order follows position, so the strip is
// reached between the controls above it and its tab's controls.
void CardBody::createTabStrips() {
    for (int g = 0; g < (int)plan_.tabGroups.size(); ++g) {
        auto& group = plan_.tabGroups[(size_t)g];
        juce::StringArray titles;
        for (int section : group.sections)
            titles.add(plan_.tabTitle(section));
        auto* strip = new synth::ui::CardSegmentedSwitch(kTabStripTitle, titles);
        widgets_.add(strip);
        strip->setComponentID("cardTabStrip");
        strip->setTooltip(kTabStripTooltip);
        strip->setLabelClearRight((int)(synth::ui::kParkedEdgeMargin + ModuleComponent::kKnobLandingDotDiameter) +
                                  kTitleGapBeforeDot);
        strip->setSelectedIndex(group.selected, juce::dontSendNotification);
        strip->onChange = [this, g](int tab) { selectTab(g, tab); };
        // A press on a parked cable's dot (it sits on a tab button) goes to the card: a click opens the tab's
        // modulations, a drag picks the cable up.
        strip->declinesPress = [this, strip](juce::Point<int> p) {
            return host_->parkedDotChannelAt(host_->hostComponent().getLocalPoint(strip, p)).has_value();
        };
        host_->hostComponent().addAndMakeVisible(strip);
        group.strip = strip;
    }
}

juce::Component* CardBody::getTabStrip(int group) const {
    return group >= 0 && group < (int)plan_.tabGroups.size() ? plan_.tabGroups[(size_t)group].strip : nullptr;
}

int CardBody::getSelectedTab(int group) const {
    return group >= 0 && group < (int)plan_.tabGroups.size() ? plan_.tabGroups[(size_t)group].selected : -1;
}

// A tab switch changes which knobs are on the card, so the cables re-anchor (the graph's content
// changed) as well as the card re-laying itself out. The ends glide there (ModuleComponent::glideCableEnds, recorded
// before the switch): onto the new tab's knobs, and off the old tab's to their jack or to the strip.
void CardBody::selectTab(int group, int tab) {
    if (group < 0 || group >= (int)plan_.tabGroups.size())
        return;
    auto& tabs = plan_.tabGroups[(size_t)group];
    if (tab < 0 || tab >= (int)tabs.sections.size() || tab == tabs.selected)
        return;
    host_->glideCableEnds();
    tabs.selected = tab;
    if (auto* strip = dynamic_cast<synth::ui::CardSegmentedSwitch*>(tabs.strip))
        strip->setSelectedIndex(tab, juce::dontSendNotification);
    applyVisibility();
    host_->hostResized();
    host_->hostComponent().repaint();
    host_->moduleContentChanged();
    if (onTabSelected)
        onTabSelected();
}

bool CardBody::isTabbed(const juce::Component& widget) const {
    for (int i = 0; i < (int)plan_.items.size(); ++i)
        if (plan_.items[(size_t)i].widget == &widget)
            return plan_.isTabbed(i);
    return false;
}

juce::Component* CardBody::tabStripOf(const juce::Component& widget) const {
    for (const auto& item : plan_.items)
        if (item.widget == &widget && item.section >= 0)
            if (const int group = plan_.sections[(size_t)item.section].tabGroup; group >= 0)
                return plan_.tabGroups[(size_t)group].strip;
    return nullptr;
}

void CardBody::showTabOf(const juce::Component& widget) {
    for (const auto& item : plan_.items) {
        if (item.widget != &widget || item.section < 0)
            continue;
        const int group = plan_.sections[(size_t)item.section].tabGroup;
        if (group < 0)
            return;
        const auto& sections = plan_.tabGroups[(size_t)group].sections;
        const auto at = std::find(sections.begin(), sections.end(), item.section);
        if (at != sections.end())
            selectTab(group, (int)(at - sections.begin()));
        return;
    }
}

juce::Component* CardBody::tabButtonOf(const juce::Component& widget) const {
    for (const auto& item : plan_.items) {
        if (item.widget != &widget || item.section < 0)
            continue;
        const int group = plan_.sections[(size_t)item.section].tabGroup;
        if (group < 0)
            return nullptr;
        const auto& tabs = plan_.tabGroups[(size_t)group];
        const auto at = std::find(tabs.sections.begin(), tabs.sections.end(), item.section);
        auto* strip = dynamic_cast<synth::ui::CardSegmentedSwitch*>(tabs.strip);
        return strip != nullptr && at != tabs.sections.end() ? strip->getSegment((int)(at - tabs.sections.begin()))
                                                             : nullptr;
    }
    return nullptr;
}

void CardBody::setParkedTabDots(const std::vector<juce::Point<float>>& dots) {
    const auto mark = [&](synth::ui::CardSegmentedSwitch& strip) {
        for (int i = 0; i < strip.getNumSegments(); ++i) {
            bool parked = false;
            if (!dots.empty() && strip.isVisible()) {
                const auto segment = strip.getSegment(i)->getBounds().toFloat();
                for (const auto& dot : dots)
                    parked = parked || segment.contains(strip.getLocalPoint(&host_->hostComponent(), dot));
            }
            strip.setSegmentDotParked(i, parked);
        }
    };
    for (const auto& group : plan_.tabGroups)
        if (auto* strip = dynamic_cast<synth::ui::CardSegmentedSwitch*>(group.strip))
            mark(*strip);
    // A choice drawn as segments takes a parked dot too (the Sampler's Mode row).
    for (const auto& item : plan_.items)
        if (auto* segmented = dynamic_cast<synth::ui::CardSegmentedSwitch*>(item.widget))
            mark(*segmented);
}

} // namespace synth
