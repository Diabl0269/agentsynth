// OnCardLaneSyncTravelTests.cpp -- a lane control that carries a Sync button (Delay Time, LFO Rate) is one
// piece in Edit Layout: every component of its cell moves by the same delta while it is dragged, nudged and moved by
// keys, and comes back with it on Esc (bug kind preview-vs-commit).

#include "AI/AIStateMapper/AIStateMapper.h"
#include "OnCardTestHelpers.h"
#include "UI/Graph/CardBody/CardBodyLaneTitle.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"
#include <algorithm>
#include <map>

using namespace oncard_test;

namespace {

constexpr int kAlt = juce::ModifierKeys::altModifier;
constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;

/** Every component of the lane cell outlined as `key`: its widget, caption and hosted Sync button. */
std::vector<juce::Component*> partsOf(ModuleComponent& card, const juce::String& key) {
    const auto& plan = card.getCardBody()->getPlan();
    std::vector<juce::Component*> parts;
    for (int i = 0; i < (int)plan.items.size(); ++i) {
        const auto& item = plan.items[(size_t)i];
        if (item.param == nullptr || item.param->paramID != key || item.widget == nullptr || !item.widget->isVisible())
            continue;
        parts.push_back(item.widget);
        if (item.label != nullptr && item.label->isVisible())
            parts.push_back(item.label);
        // The button names one member of a swap group (Rate in Hz or as a note value) as its host.
        const auto hosts = [&](int host) {
            return host == i || (item.swapGroup >= 0 && plan.items[(size_t)host].swapGroup == item.swapGroup);
        };
        const int onTitle = synth::cardbody::laneTitleSyncOf(plan, item.section); // no control's own
        for (const auto& sync : plan.items)
            if (&sync - plan.items.data() != onTitle && sync.isLaneSync(plan) && sync.widget != nullptr &&
                sync.widget->isVisible() && std::any_of(sync.syncHosts.begin(), sync.syncHosts.end(), hosts))
                parts.push_back(sync.widget);
        break;
    }
    return parts;
}

std::vector<juce::Point<int>> positions(const std::vector<juce::Component*>& parts) {
    std::vector<juce::Point<int>> out;
    for (auto* part : parts)
        out.push_back(part->getPosition());
    return out;
}

/** Where the Sync button stands from the caption it ends (a rebuilt card may size a control anew in another lane, but
 *  the two always read as one). */
juce::String syncFromCaption(const std::vector<juce::Component*>& parts) {
    return parts.size() < 3 ? juce::String()
                            : (parts[2]->getPosition() - parts[1]->getRight() * juce::Point<int>(1, 0) -
                               juce::Point<int>(0, parts[1]->getY()))
                                  .toString();
}

void expectOneDelta(const std::vector<juce::Component*>& parts, const std::vector<juce::Point<int>>& before,
                    const juce::String& when) {
    const auto delta = parts.front()->getPosition() - before.front();
    for (size_t i = 1; i < parts.size(); ++i)
        EXPECT_EQ((parts[i]->getPosition() - before[i]).toString(), delta.toString())
            << when << ": part " << i << " (" << parts[i]->getTitle() << ") did not travel with its control";
}

} // namespace

TEST(OnCardLaneSyncTravel, EveryPartOfEveryLaneCellTravelsByOneDeltaThroughHoverEscAndNudge) {
    ModuleLibraryComponent library;
    auto types = library.getDraggableModuleNames();
    for (const char* extra : {"Amp Env", "Filter Env"})
        types.addIfNotAlreadyThere(extra);
    juce::StringArray hosts;
    int cells = 0;
    for (const auto& type : types) {
        juce::StringArray keys;
        {
            OnCardRig probe;
            auto processor = synth::AIStateMapper::createModule(type);
            if (processor == nullptr)
                continue;
            const auto id = probe.add(std::move(processor), 200, 200);
            auto* editor = probe.openOnCard(id);
            if (editor == nullptr || probe.card(id)->getCardBody() == nullptr)
                continue;
            for (const auto& item : probe.card(id)->getCardBody()->getPlan().items) {
                if (item.param == nullptr)
                    continue;
                auto* outline = editor->getOutlineForTest(item.param->paramID);
                if (outline != nullptr && outline->isLane() && !outline->isPanelOnly() && !outline->isPassThrough() &&
                    item.widget != nullptr && item.widget->isVisible())
                    keys.addIfNotAlreadyThere(item.param->paramID);
            }
        }
        for (const auto& key : keys) {
            OnCardRig rig;
            const auto id = rig.add(synth::AIStateMapper::createModule(type), 200, 200);
            auto* editor = rig.openOnCard(id);
            ASSERT_NE(editor, nullptr);
            const auto context = type + " " + key;
            auto parts = partsOf(*rig.card(id), key);
            if (parts.empty())
                continue;
            ++cells;
            if (parts.size() > 2)
                hosts.add(context);
            const auto home = positions(parts);
            const auto shape = syncFromCaption(parts);
            const auto partCount = parts.size();

            for (const auto by : {juce::Point<int>(70, 6), juce::Point<int>(-70, 40), juce::Point<int>(5, 90)}) {
                Pointer p(*editor, key);
                p.moveBy(by);
                expectOneDelta(parts, home, context + " hovering " + by.toString());
                editor->getOutlineForTest(key)->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
                editor->finishMotionForTest();
                for (size_t i = 0; i < parts.size(); ++i)
                    EXPECT_EQ(parts[i]->getPosition().toString(), home[i].toString()) << context << " after Esc";
                p.release();
            }
            for (const int arrow : {juce::KeyPress::rightKey, juce::KeyPress::downKey}) {
                editor->getOutlineForTest(key)->keyPressed(juce::KeyPress(arrow, juce::ModifierKeys(kShiftAlt), 0));
                expectOneDelta(parts, home, context + " nudged by keys");
            }
            editor->flushNudgeForTest();
            editor->runQueuedSyncForTest();
            parts = partsOf(*rig.card(id), key);
            EXPECT_EQ(syncFromCaption(parts), shape) << context << " after the nudge was written";

            for (const int arrow : {juce::KeyPress::rightKey, juce::KeyPress::leftKey, juce::KeyPress::downKey}) {
                editor->getOutlineForTest(key)->keyPressed(juce::KeyPress(arrow, juce::ModifierKeys(kAlt), 0));
                editor->runQueuedSyncForTest();
                parts = partsOf(*rig.card(id), key);
                ASSERT_EQ(parts.size(), partCount) << context;
                EXPECT_EQ(syncFromCaption(parts), shape) << context << " after an Alt+arrow move";
            }
        }
    }
    EXPECT_GT(cells, 40) << "the sweep reaches the lane cells";
    for (const char* type : {"Delay ", "LFO "})
        EXPECT_TRUE(hosts.joinIntoString(",").contains(type))
            << type << "has a Sync host the sweep covers; hosts: " << hosts.joinIntoString(", ");
}
