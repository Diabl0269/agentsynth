// OnCardEditorGroupTests.cpp -- a hidden control shown again returns to its own group, and a control dragged
// onto another group moves into it (one undo step), through the real panel rows and mouse handlers; and no drag over
// any group of any card ever leaves two controls on each other.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/FilterModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/OscillatorModule.h"
#include "OnCardTestHelpers.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutOutline.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardCells.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardLayoutMath.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"
#include <algorithm>
#include <map>
#include <set>

using namespace oncard_test;

namespace {

constexpr int kCommand = juce::ModifierKeys::commandModifier;

/** The id of the layout section that lists `paramId`, or empty. */
juce::String sectionIdOf(const synth::CardLayout& layout, const juce::String& paramId) {
    for (const auto& section : layout.sections)
        for (const auto& item : section.items)
            if (const auto* param = std::get_if<synth::CardParamItem>(&item);
                param != nullptr && param->paramId == paramId)
                return section.id;
    return {};
}

struct Oscillator {
    OnCardRig rig;
    NodeID id = addRowOscillator(rig, 100, 100);
    CardLayoutOnCardEditor* editor = rig.openOnCard(id);
};

} // namespace

// Regression test for FRO706: Add control put a hidden Detune in the Output group.
TEST(OnCardEditorGroups, ADetuneHiddenAndAddedBackIsInTheUnisonGroupAgain) {
    Oscillator osc;
    ASSERT_NE(osc.editor, nullptr);
    hideThroughPanel(osc.rig, *osc.editor, "detune");
    ASSERT_EQ(osc.editor->getOutlineForTest("detune"), nullptr);

    auto* panel = openAddPanel(osc.rig, *osc.editor);
    ASSERT_NE(panel, nullptr);
    clickRow(*panel->getRowForTest("detune"));

    const auto layout = osc.rig.storedLayout(osc.id);
    ASSERT_TRUE(layout.has_value());
    EXPECT_FALSE(layout->hidden.contains("detune"));
    EXPECT_EQ(sectionIdOf(*layout, "detune"), "unison");
    ASSERT_NE(osc.editor->getOutlineForTest("detune"), nullptr);
    EXPECT_EQ(osc.editor->getCellRectForTest("detune").getY(), osc.editor->getCellRectForTest("unison").getY())
        << "on the Unison row";
}

TEST(OnCardEditorGroups, DraggingLevelFromOutputOntoUnisonMovesItIntoThatGroupAsOneUndoStep) {
    Oscillator osc;
    ASSERT_NE(osc.editor, nullptr);
    const auto level = osc.editor->getCellRectForTest("level");
    const auto unison = osc.editor->getCellRectForTest("unison");
    const auto detune = osc.editor->getCellRectForTest("detune");
    ASSERT_LT(unison.getY(), level.getY());
    const int serial = osc.rig.canvas.undo.getEditSerial();

    Pointer pointer(*osc.editor, "level");
    pointer.moveBy({detune.getRight() + 20 - level.getCentreX(), unison.getCentreY() - level.getCentreY()}, kCommand);
    EXPECT_TRUE(osc.editor->isDraggingForTest());
    pointer.release();

    const auto layout = osc.rig.storedLayout(osc.id);
    ASSERT_TRUE(layout.has_value());
    EXPECT_EQ(sectionIdOf(*layout, "level"), "unison") << "now an item of the Unison group";
    EXPECT_NE(sectionIdOf(*layout, "pan"), "unison") << "Pan stayed in Output";
    const auto* item = storedItem(*layout, "level");
    ASSERT_NE(item, nullptr);
    EXPECT_TRUE(item->at.has_value()) << "at the drop position";
    EXPECT_EQ(osc.rig.canvas.undo.getEditSerial(), serial + 1) << "one write";
    EXPECT_EQ(osc.editor->getLastAnnouncementForTest(), "Level moved to Unison");
    const auto landed = osc.editor->getCellRectForTest("level");
    for (const auto* other : {"unison", "detune"})
        EXPECT_FALSE(landed.intersects(osc.editor->getCellRectForTest(other)))
            << other; // flush is fine, overlap is not

    ASSERT_TRUE(osc.rig.canvas.undo.undo());
    osc.editor->runQueuedSyncForTest();
    EXPECT_TRUE(isUntouchedRowOscillator(osc.rig.storedLayout(osc.id))) << "undo puts everything back";
    EXPECT_EQ(osc.editor->getCellRectForTest("level"), level);
}

// ---- A control dropped on another group's row lands where it was aimed (Filter's large Cutoff) ----

namespace {

struct FilterOpen {
    OnCardRig rig;
    NodeID id = rig.add(std::make_unique<FilterModule>(), 200, 200);
    CardLayoutOnCardEditor* editor = rig.openOnCard(id);

    juce::Rectangle<int> cell(const juce::String& key) const { return editor->getCellRectForTest(key); }

    // Moves `key` with the pointer ending at `target` (card pixels); the drag is left unreleased in the returned
    // pointer.
    std::unique_ptr<Pointer> dragTo(const juce::String& key, juce::Point<int> target) {
        auto pointer = std::make_unique<Pointer>(*editor, key);
        pointer->moveBy(target - cell(key).getCentre(), kCommand);
        return pointer;
    }

    bool sameRow(const juce::String& a, const juce::String& b) const {
        return cell(a).getY() < cell(b).getBottom() && cell(b).getY() < cell(a).getBottom();
    }

    void expectInsideCard(const std::vector<juce::String>& keys) {
        const auto g = synth::cardbody::BodyGeometry::forCardWidth(rig.card(id)->getWidth());
        for (size_t i = 0; i < keys.size(); ++i) {
            EXPECT_GE(cell(keys[i]).getX(), g.contentX) << keys[i];
            EXPECT_LE(cell(keys[i]).getRight(), g.contentX + g.contentW) << keys[i];
            for (size_t j = i + 1; j < keys.size(); ++j)
                EXPECT_FALSE(cell(keys[i]).intersects(cell(keys[j]))) << keys[i] << " and " << keys[j];
        }
    }
};

} // namespace

// Regression test for FRO1761: Cutoff dropped onto the Level row ended on a row of its own below it.
TEST(OnCardEditorCrossGroupDrop, CutoffDroppedOnTheLevelRowJoinsThatRow) {
    FilterOpen open;
    ASSERT_NE(open.editor, nullptr);
    const auto level = open.cell("outputLevel");
    for (const int dx : {-30, 20, 60}) {
        FilterOpen fresh;
        auto pointer = fresh.dragTo("cutoff", {fresh.cell("outputLevel").getCentreX() + dx, level.getCentreY()});
        pointer->release();
        EXPECT_TRUE(fresh.sameRow("cutoff", "outputLevel")) << "pointer " << dx << " from Level's centre";
        EXPECT_TRUE(fresh.sameRow("cutoff", "keyTrack")) << dx;
        fresh.expectInsideCard({"cutoff", "outputLevel", "keyTrack"});
    }
}

TEST(OnCardEditorCrossGroupDrop, CutoffDroppedOnThePanRowJoinsThatRow) {
    for (const int dx : {-30, 20, 60}) {
        FilterOpen open;
        ASSERT_NE(open.editor, nullptr);
        auto pointer = open.dragTo("cutoff", {open.cell("pan").getCentreX() + dx, open.cell("pan").getCentreY()});
        pointer->release();
        EXPECT_TRUE(open.sameRow("cutoff", "pan")) << dx;
        EXPECT_TRUE(open.sameRow("cutoff", "mix")) << dx;
        open.expectInsideCard({"cutoff", "pan", "mix"});
    }
}

TEST(OnCardEditorCrossGroupDrop, CutoffStillJoinsResonancesRowAndDraggedBackLandsWhereItBegan) {
    FilterOpen open;
    ASSERT_NE(open.editor, nullptr);
    const auto start = open.cell("cutoff");
    open.dragTo("cutoff", open.cell("resonance").getCentre())->release();
    EXPECT_TRUE(open.sameRow("cutoff", "resonance")) << "its own group's row, as before";
    EXPECT_TRUE(open.sameRow("cutoff", "drive"));
    open.expectInsideCard({"cutoff", "resonance", "drive"});

    open.dragTo("cutoff", open.cell("outputLevel").getCentre())->release();
    ASSERT_TRUE(open.sameRow("cutoff", "outputLevel"));
    open.dragTo("cutoff", start.getCentre())->release();
    EXPECT_EQ(open.cell("cutoff").getPosition(), start.getPosition()) << "back on the row it began on";
}

// A drag to another group shows the dropped control and the target's row as the commit leaves them; the group it
// left keeps its hole until the release (the cards below do not move under a drag), so only the target's cells are
// compared. One undo step puts everything back.
TEST(OnCardEditorCrossGroupDrop, ThePreviewIsTheCommitInTheTargetRowAndOneUndoPutsEverythingBack) {
    FilterOpen open;
    ASSERT_NE(open.editor, nullptr);
    std::map<juce::String, juce::Rectangle<int>> before;
    const std::vector<juce::String> keys{"cutoff", "resonance", "drive", "keyTrack", "outputLevel", "mix", "pan"};
    for (const auto& k : keys)
        before[k] = open.cell(k);

    auto pointer = open.dragTo("cutoff", open.cell("outputLevel").getCentre());
    std::map<juce::String, juce::Rectangle<int>> preview;
    for (const auto& k : keys)
        preview[k] = open.cell(k);
    pointer->release();
    for (const auto* k : {"keyTrack", "outputLevel"}) {
        EXPECT_EQ(open.cell("cutoff").getX() - open.cell(k).getX(), preview["cutoff"].getX() - preview[k].getX()) << k;
        EXPECT_EQ(open.cell("cutoff").getY() - open.cell(k).getY(), preview["cutoff"].getY() - preview[k].getY()) << k;
    }

    ASSERT_TRUE(open.rig.canvas.undo.undo());
    open.editor->runQueuedSyncForTest();
    for (const auto& k : keys)
        EXPECT_EQ(open.cell(k), before[k]) << k << " after one undo";
}

TEST(OnCardEditorCrossGroupDrop, EscapeMidDragPutsEverythingBack) {
    FilterOpen open;
    ASSERT_NE(open.editor, nullptr);
    std::map<juce::String, juce::Rectangle<int>> before;
    const std::vector<juce::String> keys{"cutoff", "resonance", "drive", "keyTrack", "outputLevel", "mix", "pan"};
    for (const auto& k : keys)
        before[k] = open.cell(k);
    auto pointer = open.dragTo("cutoff", open.cell("outputLevel").getCentre());
    ASSERT_TRUE(open.editor->sendEscapeToDragForTest());
    for (const auto& k : keys)
        EXPECT_EQ(open.cell(k), before[k]) << k;
}

// land-off-aim guard: on every built-in card, a control of every group (and the card's tallest one) dropped on the
// first row of every other group lands on that row whenever the row's boxes and the dropped one fit the content width
// side by side, however the group laid its cells out. It never silently starts a row of its own while the width allows.
TEST(OnCardEditorCrossGroupDrop, EveryBuiltInCardsControlDroppedOnAnotherGroupsFirstRowJoinsItWhereTheWidthAllows) {
    ModuleLibraryComponent library;
    auto types = library.getDraggableModuleNames();
    for (const char* extra : {"Amp Env", "Filter Env"})
        types.addIfNotAlreadyThere(extra);
    int dropsChecked = 0;
    for (const auto& type : types) {
        auto processor = synth::AIStateMapper::createModule(type);
        if (processor == nullptr)
            continue;
        OnCardRig rig;
        const auto id = rig.add(std::move(processor), 200, 200);
        const auto* body = rig.card(id) != nullptr ? rig.card(id)->getCardBody() : nullptr;
        if (body == nullptr || !body->drawsFromLayout())
            continue;
        auto* editor = rig.openOnCard(id);
        if (editor == nullptr)
            continue;
        const auto g = rig.card(id)->bodyGeometry();
        const auto cells = synth::ui::collectCells(*rig.card(id));
        std::vector<size_t> movers;
        std::map<int, size_t> firstOfSection;
        size_t tallest = cells.size();
        for (size_t i = 0; i < cells.size(); ++i) {
            if (cells[i].panelOnly || cells[i].lane)
                continue;
            firstOfSection.emplace(cells[i].section, i);
            if (tallest == cells.size() || cells[i].rect.getHeight() > cells[tallest].rect.getHeight())
                tallest = i;
        }
        for (const auto& entry : firstOfSection)
            movers.push_back(entry.second);
        if (tallest < cells.size() && std::find(movers.begin(), movers.end(), tallest) == movers.end())
            movers.push_back(tallest);

        for (const size_t m : movers)
            for (const auto& entry : firstOfSection) {
                const int target = entry.first;
                if (target == cells[m].section)
                    continue;
                // The target's first row: its cells that share the topmost cell's vertical extent.
                std::vector<size_t> row;
                for (size_t i = 0; i < cells.size(); ++i)
                    if (!cells[i].panelOnly && !cells[i].lane && cells[i].section == target)
                        row.push_back(i);
                std::sort(row.begin(), row.end(),
                          [&](size_t a, size_t b) { return cells[a].rect.getY() < cells[b].rect.getY(); });
                const auto top = cells[row.front()].rect;
                std::erase_if(row, [&](size_t i) {
                    return !cells[i].rect.getUnion(top).isEmpty() && cells[i].rect.getY() >= top.getBottom();
                });
                int rowRight = 0;
                int rowWidth = 0;
                for (size_t i : row) {
                    rowRight = std::max(rowRight, cells[i].rect.getRight());
                    rowWidth += cells[i].rect.getWidth();
                }

                Pointer pointer(*editor, cells[m].key);
                // Aim so the mover's left edge sits just past the row's right end (its centre, clamped inside the
                // content).
                const int half = cells[m].rect.getWidth() / 2;
                pointer.moveBy(
                    {std::min(rowRight + 5 + half, g.contentX + g.contentW - half) - cells[m].rect.getCentreX(),
                     top.getCentreY() - cells[m].rect.getCentreY()},
                    kCommand);
                pointer.release();
                ++dropsChecked;

                const auto landed = editor->getCellRectForTest(cells[m].key);
                // The Sequencers' first groups sit side by side, sharing their rows' height: a drop at that height is
                // as much on the other group as on this one, so which group takes it is not the row's to promise.
                const bool sharesHeight =
                    std::any_of(cells.begin(), cells.end(), [&](const synth::ui::OnCardCell& other) {
                        return !other.panelOnly && other.section != target && other.section != cells[m].section &&
                               other.rect.getY() < top.getBottom() && top.getY() < other.rect.getBottom();
                    });
                const bool fits = !sharesHeight && rowWidth + landed.getWidth() <= g.contentW;
                bool joined = false;
                for (size_t i : row) {
                    const auto mate = editor->getCellRectForTest(cells[i].key);
                    joined = joined || (landed.getY() < mate.getBottom() && mate.getY() < landed.getBottom());
                }
                if (fits)
                    EXPECT_TRUE(joined) << type << ": " << cells[m].key << " onto the row of "
                                        << cells[row.front()].key;
                rig.canvas.undo.undo();
                editor->runQueuedSyncForTest();
            }
    }
    EXPECT_GT(dropsChecked, 10) << "the walk reached the cards' groups (a lane card has no row to drop onto)";
}

namespace {

using Rect = juce::Rectangle<int>;

/** Where every cell of the card stands in the editor right now, by key. */
std::map<juce::String, Rect> cellRects(const CardLayoutOnCardEditor& editor, const std::vector<juce::String>& keys,
                                       const juce::String& dragged = {}) {
    std::map<juce::String, Rect> rects;
    for (const auto& key : keys)
        rects[key] = editor.getCellRectForTest(key);
    // The lifted control keeps its own size under the pointer until the release resizes it to the target group's, so
    // while it hovers its dashed slot (the cell as the drop will leave it) stands for it.
    if (dragged.isNotEmpty() && !editor.getDropSlotForTest().isEmpty())
        rects[dragged] = editor.getDropSlotForTest();
    return rects;
}

/** Failure text for the first pair of cells that share any area (a 1 px overlap counts), else empty. */
juce::String collision(const std::map<juce::String, Rect>& now) {
    for (auto a = now.begin(); a != now.end(); ++a)
        for (auto b = std::next(a); b != now.end(); ++b)
            if (a->second.intersects(b->second))
                return a->first + " " + a->second.toString() + " overlaps " + b->first + " " + b->second.toString();
    return {};
}

using Chrome = std::map<juce::String, std::pair<Rect, int>>;

/** What one stage of a drag is held against: the card's parts that are not cells and where every cell and part stood at
 *  rest, the group each cell is in, and which groups carry a title (a titled group keeps a gap under its last row). */
struct Standing {
    Chrome restChrome;
    std::map<juce::String, Rect> restRects;
    std::set<int> titled;
};

/** The first part of the card that is not a cell (a group title, a view, a footer button, the More row) lying on a cell
 *  of another group (or within 1 px of one, when that group is titled), except a pair that has not moved since rest,
 *  else empty. `sectionOf` names each cell's group. */
juce::String crowding(const Chrome& chrome, const std::map<juce::String, Rect>& rects,
                      const std::map<juce::String, int>& sectionOf, const Standing& rest) {
    for (const auto& [chromeKey, part] : chrome)
        for (const auto& [key, rect] : rects) {
            const auto group = sectionOf.find(key);
            if (group != sectionOf.end() && group->second == part.second)
                continue;
            const bool titled = group != sectionOf.end() && rest.titled.count(group->second) > 0;
            if (!(titled ? rect.expanded(1) : rect).intersects(part.first))
                continue;
            const auto was = rest.restChrome.find(chromeKey);
            const auto wasCell = rest.restRects.find(key);
            if (was != rest.restChrome.end() && wasCell != rest.restRects.end() && was->second.first == part.first &&
                wasCell->second == rect)
                continue;
            return chromeKey + " " + part.first.toString() + " touches " + key + " " + rect.toString();
        }
    return {};
}

/** A segmented row as wide as the card. The rebuild after a drop can give it another width than the preview planned
 *  once it changed group, so after the drop (only) its outline is not compared. */
constexpr int kWideRow = 200;

/** Failure text for the first pair of drawn outlines (the dashed lines, past their cells) that overlap or touch, else
 *  empty. A control being held (`lifted`) floats over the card, so it is left out, as is a pair that stands as far
 *  apart as it did in `rest`: that spacing is the stored layout's own (it may have moved down whole), not a drag's. */
juce::String outlineCollision(CardLayoutOnCardEditor& editor, const std::vector<juce::String>& keys,
                              const std::map<juce::String, Rect>& rest, const juce::String& lifted = {},
                              bool wideRowsExempt = false) {
    std::vector<std::pair<juce::String, juce::Rectangle<float>>> drawn;
    for (const auto& key : keys)
        if (auto* outline = key != lifted ? editor.getOutlineForTest(key) : nullptr)
            drawn.emplace_back(key, outline->getOutlineArea() +
                                        (outline->getPosition() - CardLayoutOnCardEditor::cardOffset()).toFloat());
    const auto wide = [&editor](const juce::String& key) {
        return editor.getCellRectForTest(key).getWidth() >= kWideRow;
    };
    const auto apart = [&](const juce::String& a, const juce::String& b, bool atRest) {
        return atRest ? rest.at(a).getPosition() - rest.at(b).getPosition()
                      : editor.getCellRectForTest(a).getPosition() - editor.getCellRectForTest(b).getPosition();
    };
    for (size_t a = 0; a < drawn.size(); ++a)
        for (size_t b = a + 1; b < drawn.size(); ++b) {
            const auto& [first, one] = drawn[a];
            const auto& [second, two] = drawn[b];
            if ((wideRowsExempt && (wide(first) || wide(second))) ||
                !one.expanded(0.25f).intersects(two.expanded(0.25f)) ||
                apart(first, second, false) == apart(first, second, true))
                continue;
            return "outlines of " + first + " " + one.toString() + " and " + second + " " + two.toString();
        }
    return {};
}

/** Where the pointer is sent for each group: the centre of each of its cells, and just below its last row. */
std::vector<juce::Point<int>> aimsOf(const std::vector<synth::ui::OnCardCell>& cells, int section) {
    std::vector<juce::Point<int>> aims;
    int bottom = 0;
    int left = 0;
    for (const auto& c : cells)
        if (c.section == section) {
            aims.push_back(c.rect.getCentre());
            if (c.rect.getBottom() > bottom) {
                bottom = c.rect.getBottom();
                left = c.rect.getX();
            }
        }
    if (!aims.empty())
        aims.push_back({left + 4, bottom + 2});
    return aims;
}

/** The module's built-in layout with every lane (and the mode row) drawn as a stacked grid group: the built-in cards
 * are lane grids, which Edit Layout does not drag, so the sweep gives each module the row form a user's stored layout
 * has. */
std::optional<synth::CardLayout> stackedLayoutOf(ModuleBase& module) {
    const auto* entry = synth::DefaultCardLayouts::builtIn().find(synth::AIStateMapper::getFactoryTypeName(&module));
    if (entry == nullptr)
        return std::nullopt;
    auto layout = entry->layout;
    for (auto& section : layout.sections)
        if (section.presentation == synth::CardPresentation::Lane)
            section.presentation = synth::CardPresentation::Grid;
    return layout;
}

struct Counts {
    int cards = 0;
    int drags = 0;
    int steps = 0;
};

/** Every control of the open editor dragged to every aim of every group, checked at every hover step, after the drop
 *  and after the undo. */
void sweepCard(const juce::String& context, OnCardRig& rig, NodeID id, CardLayoutOnCardEditor& editor,
               ModuleComponent& card, Counts& counts) {
    const auto cells = synth::ui::collectCells(card);
    std::vector<juce::String> keys;
    std::vector<int> sections;
    for (const auto& c : cells) {
        keys.push_back(c.key);
        if (!c.panelOnly && std::find(sections.begin(), sections.end(), c.section) == sections.end())
            sections.push_back(c.section);
    }
    const auto baseline = cellRects(editor, keys);
    ASSERT_EQ(collision(baseline), juce::String()) << context << " at rest";
    std::map<juce::String, int> sectionOf;
    for (const auto& c : cells)
        sectionOf[c.key] = c.section;
    Standing rest{editor.getChromeRectsForTest(), baseline, {}};
    for (const auto& [key, part] : rest.restChrome)
        if (key.startsWith("group:"))
            rest.titled.insert(part.second);
    ++counts.cards;
    for (const auto& moving : cells) {
        if (moving.panelOnly)
            continue;
        for (const int section : sections)
            for (const auto aim : aimsOf(cells, section)) {
                const auto where =
                    context + " / " + moving.key + " -> group " + juce::String(section) + " at " + aim.toString();
                const auto crowded = [&](const juce::String& stage, const std::map<juce::String, Rect>& rects,
                                         std::map<juce::String, int> landed) {
                    EXPECT_EQ(crowding(editor.getChromeRectsForTest(), rects, landed, rest), juce::String())
                        << where << " " << stage;
                };
                const auto hoveredOver = [&] { // the dragged control is in the group it is over now
                    auto landed = sectionOf;
                    const int over = editor.getDropSectionForTest();
                    landed[moving.key] = over >= 0 ? over : moving.section;
                    return landed;
                };
                const auto from = editor.getCellRectForTest(moving.key).getCentre();
                const auto by = aim - from;
                {
                    Pointer pointer(editor, moving.key);
                    for (int leg = 0; leg < 3; ++leg) {
                        pointer.moveBy({by.x / 3, by.y / 3});
                        ++counts.steps;
                        const auto bad = collision(cellRects(editor, keys, moving.key));
                        EXPECT_EQ(bad, juce::String()) << where << " while hovering (leg " << leg << ")";
                        EXPECT_EQ(outlineCollision(editor, keys, baseline, moving.key), juce::String())
                            << where << " while hovering (leg " << leg << ")";
                        crowded("crowded while hovering (leg " + juce::String(leg) + ")",
                                cellRects(editor, keys, moving.key), hoveredOver());
                    }
                    pointer.moveBy({by.x - 3 * (by.x / 3), by.y - 3 * (by.y / 3)});
                    ++counts.steps;
                    EXPECT_EQ(collision(cellRects(editor, keys, moving.key)), juce::String()) << where << " hovering";
                    EXPECT_EQ(outlineCollision(editor, keys, baseline, moving.key), juce::String())
                        << where << " hovering";
                    crowded("crowded hovering", cellRects(editor, keys, moving.key), hoveredOver());
                    pointer.release();
                }
                ++counts.drags;
                EXPECT_EQ(collision(cellRects(editor, keys)), juce::String()) << where << " after the drop";
                EXPECT_EQ(outlineCollision(editor, keys, baseline, {}, true), juce::String())
                    << where << " after the drop";
                std::map<juce::String, int> droppedInto;
                if (const auto* now = rig.card(id)) // the drop rebuilt the card
                    for (const auto& c : synth::ui::collectCells(*now))
                        droppedInto[c.key] = c.section;
                crowded("crowded after the drop", cellRects(editor, keys), droppedInto);
                if (rig.canvas.undo.canUndo()) {
                    rig.canvas.undo.undo();
                    editor.runQueuedSyncForTest();
                }
                const auto back = cellRects(editor, keys);
                EXPECT_EQ(collision(back), juce::String()) << where << " after the undo";
                EXPECT_EQ(outlineCollision(editor, keys, baseline), juce::String()) << where << " after the undo";
                EXPECT_TRUE(back == baseline) << where << ": the undo returns every control";
            }
    }
}

} // namespace

// Regression test for FRO2424: hovering Detune over the Octave group pushed Glide onto Unison's row, because only the
// target group's cells moved while the group grew over the one below. Every module that draws controls in groups, every
// control of it, every group of the card (the cell centres and the strip under the last row): no two cells intersect
// at any step of the hover, after the drop and after the undo. No module or control is skipped.
TEST(CardBodyOverlap, EveryEditLayoutDragPreviewAndDropKeepsCellsApart) {
    ModuleLibraryComponent library;
    auto types = library.getDraggableModuleNames();
    for (const char* extra : {"Track In", "Rec Tap", "Track Audio", "Channel Strip", "Master", "Amp Env", "Filter Env"})
        types.addIfNotAlreadyThere(extra);
    Counts counts;
    for (const auto& type : types) {
        OnCardRig rig;
        auto processor = synth::AIStateMapper::createModule(type);
        if (processor == nullptr)
            continue;
        auto* module = dynamic_cast<ModuleBase*>(processor.get());
        const auto stacked = module != nullptr ? stackedLayoutOf(*module) : std::nullopt;
        NodeID id;
        if (stacked.has_value()) {
            id = rig.canvas.add(std::move(processor), 200, 200, *stacked);
            rig.canvas.editor.updateComponents();
        } else {
            id = rig.add(std::move(processor), 200, 200);
        }
        auto* card = rig.card(id);
        ASSERT_NE(card, nullptr) << type;
        auto* editor = rig.openOnCard(id);
        if (editor == nullptr)
            continue; // a hosted plugin has its picker instead of Edit Layout
        editor->runQueuedSyncForTest();
        sweepCard(type, rig, id, *editor, *card, counts);
    }
    EXPECT_GE(counts.cards, 15) << "the sweep reaches the module types";
    EXPECT_GT(counts.drags, 300) << "the sweep drags controls";
}
