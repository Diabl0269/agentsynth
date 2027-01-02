// PointEditorBehaviourMatrixTests.cpp -- every point editor edits points the same way (docs/control/point-editing.md),
// checked by one matrix: the rows are the editors (a driver each, PointEditorMatrix*Rows.cpp), the columns the shared
// behaviours (PointEditorMatrixProbes.cpp), and every cell runs the same script of real key and mouse events through
// the editor's own handlers. A cell is one of:
//   pass            the behaviour works (the default);
//   NotApplicable   the editor cannot have it, with the reason (kNotApplicable);
//   missing         it does not work yet (kMissingBehaviours: editor, behaviour, why, ticket).
// kMissingBehaviours may only shrink: a missing cell that now passes fails the test until it is removed, and a cell
// that is neither listed nor passing fails by name. A second test runs every column again on the editors that can
// zoom, zoomed in, so an edit that reads the pointer without going through the view fails there.
// PointEditorDiscoveryTests.cpp checks that every point editor in Source is a row (or is named not to be one).
#include "PointEditorMatrixProbes.h"
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

using namespace point_matrix;

namespace {

struct Cell {
    const char* editor;
    const char* behaviour;
    const char* reason;
};

struct MissingCell {
    const char* editor;
    const char* behaviour;
    const char* reason;
    const char* ticket;
};

constexpr const char* kFixedShape = "an envelope curve has a fixed set of points: none is added, copied or removed";

constexpr const char* kRipple = "a fixed curve moves a point by its segment length and carries the later ones along";
constexpr const char* kBandSlots = "an EQ band is a slot that crosses others freely; there is no re-sorting to stop";

constexpr const char* kNoUndoHost =
    "this row has no undo manager; the mod curve and shape window rows run the same editor through one";
constexpr const char* kNoSlots = "its points are not numbered slots: they are only ever in axis order";
constexpr const char* kNoReadout = "it draws no floating value readout over a dot";
constexpr const char* kNoSegment = "no segment between points to bend";

const std::vector<Cell> kNotApplicable = {
    {"Curve editor (fixed)", "duplicate", kFixedShape},
    {"Curve editor (fixed)", "delete-next", kFixedShape},
    {"Curve editor (fixed)", "backspace-deletes", kFixedShape},
    {"Curve editor (fixed)", "double-click-add", kFixedShape},
    {"Curve editor (fixed)", "double-click-add-then-drag", kFixedShape},
    {"Curve editor (fixed)", "double-click-delete", kFixedShape},
    {"Curve editor (fixed)", "line-eases-on-add-delete", kFixedShape},
    {"Morph map", "line-eases-on-add-delete", "a 2D map draws no line through its dots"},
    {"EQ curve", "line-eases-on-add-delete",
     "the curve is drawn from its bands and is always continuous: there is no line through the dots to re-form"},
    {"Curve editor (fixed)", "right-click-menu", "a fixed point has no menu: nothing can be deleted"},
    {"Curve editor (fixed)", "undo-delete-reselects", kFixedShape},
    {"Curve editor (free)", "undo-delete-reselects", kNoUndoHost},
    {"EQ curve", "undo-delete-reselects", kNoUndoHost},
    {"Curve editor (free)", "delete-next-renumbered", kNoSlots},
    {"Curve editor (fixed)", "delete-next-renumbered", kFixedShape},
    {"Mod curve editor", "delete-next-renumbered", kNoSlots},
    {"Automation lane", "delete-next-renumbered", kNoSlots},
    {"Curve editor (shape window)", "delete-next-renumbered", kNoSlots},
    {"Morph map", "delete-next-renumbered", kNoSlots},
    {"Curve editor (free)", "readout-visibility", kNoReadout},
    {"Curve editor (fixed)", "readout-visibility", kNoReadout},
    {"Mod curve editor", "readout-visibility", kNoReadout},
    {"Automation lane", "readout-visibility", kNoReadout},
    {"Curve editor (shape window)", "readout-visibility", kNoReadout},
    {"Morph map", "readout-visibility", kNoReadout},
    {"Morph map", "box-select", "a 2D map keeps one selected dot"},
    {"Morph map", "shift-extend", "a 2D map has no order to extend along"},
    {"Morph map", "edge-scroll", "the map is drawn whole and a dot clamps inside it"},
    {"Automation lane", "zoom", "a lane is as long as the timeline and follows its zoom, which has its own gestures"},
    {"Morph map", "zoom", "its wheel sets a dot's depth and its few dots lie on a 2D map that is always drawn whole"},
    {"EQ curve", "segment-drag-follows", kNoSegment},
    {"Morph map", "segment-drag-follows", kNoSegment},
    {"Curve editor (fixed)", "stop-at-neighbour", kRipple},
    {"Curve editor (fixed)", "pass-neighbour", kRipple},
    {"Morph map", "stop-at-neighbour", "map dots have no order along an axis, so none has a neighbour to stop at"},
    {"Morph map", "pass-neighbour", "map dots have no order along an axis, so none has a neighbour to pass"},
    {"EQ curve", "stop-at-neighbour", kBandSlots},
    {"EQ curve", "pass-neighbour", kBandSlots},
    {"Morph map", "box-cursor-last-added", "a 2D map keeps one selected dot: there is no box and no group"},
    {"Morph map", "click-one-of-group", "a 2D map keeps one selected dot: there is no group to click one of"},
};

// Behaviours an editor has not got yet. May only shrink.
const std::vector<MissingCell> kMissingBehaviours = {};

const Cell* findNotApplicable(const std::string& editor, const std::string& behaviour) {
    for (const auto& cell : kNotApplicable)
        if (editor == cell.editor && behaviour == cell.behaviour)
            return &cell;
    return nullptr;
}

const MissingCell* findMissing(const std::string& editor, const std::string& behaviour) {
    for (const auto& cell : kMissingBehaviours)
        if (editor == cell.editor && behaviour == cell.behaviour)
            return &cell;
    return nullptr;
}

} // namespace

TEST(PointEditorBehaviourMatrix, EveryEditorHasEveryBehaviourOrSaysWhyNot) {
    const auto& rows = matrixRows();
    const auto& columns = behaviours();
    ASSERT_GE(rows.size(), 7u);

    std::set<std::string> editors, names;
    for (const auto& row : rows)
        editors.insert(row.name);
    for (const auto& column : columns)
        names.insert(column.name);
    for (const auto& cell : kNotApplicable) {
        EXPECT_TRUE(editors.count(cell.editor) && names.count(cell.behaviour))
            << "stale: kNotApplicable names " << cell.editor << " / " << cell.behaviour;
        EXPECT_GT(std::string(cell.reason).size(), 12u) << cell.editor << ": a NotApplicable cell needs its reason";
        EXPECT_EQ(findMissing(cell.editor, cell.behaviour), nullptr)
            << cell.editor << " / " << cell.behaviour << " is both NotApplicable and missing";
    }
    for (const auto& cell : kMissingBehaviours) {
        EXPECT_TRUE(editors.count(cell.editor) && names.count(cell.behaviour))
            << "stale: kMissingBehaviours names " << cell.editor << " / " << cell.behaviour;
        EXPECT_GT(std::string(cell.reason).size(), 12u) << cell.editor << ": a missing cell needs its reason";
        EXPECT_GT(std::string(cell.ticket).size(), 0u) << cell.editor << ": a missing cell needs its ticket";
    }

    std::ostringstream grid;
    grid << "\npoint editor matrix (ok = passes, n/a = not applicable, MISSING = listed in kMissingBehaviours)\n";
    for (const auto& row : rows) {
        grid << "  " << row.name << ":";
        for (const auto& column : columns) {
            const std::string where = row.name + " / " + column.name;
            if (findNotApplicable(row.name, column.name)) {
                grid << " " << column.name << "=n/a";
                continue;
            }
            const auto driver = row.make();
            const std::string problem = column.probe(*driver);
            if (const auto* missing = findMissing(row.name, column.name)) {
                grid << " " << column.name << "=MISSING";
                if (problem.empty())
                    ADD_FAILURE() << where << " now works: remove it from kMissingBehaviours (" << missing->ticket
                                  << ")";
            } else if (problem.empty()) {
                grid << " " << column.name << "=ok";
            } else {
                grid << " " << column.name << "=FAIL";
                ADD_FAILURE() << where << ": " << problem
                              << " (fix the editor, or list the cell in kMissingBehaviours with a ticket)";
            }
        }
        grid << "\n";
    }
    std::cout << grid.str();
}

// The same scripts with the view zoomed in on the points: every press, drag, box, key and menu has to go through the
// one view mapping. Each editor is zoomed as its window zooms it; one whose points already fill its axis is skipped by
// name only when it has no zoom at all.
TEST(PointEditorBehaviourMatrix, EveryEditorThatZoomsEditsTheSameWayZoomedIn) {
    int zoomed = 0;
    for (const auto& row : matrixRows()) {
        if (findNotApplicable(row.name, "zoom"))
            continue;
        ++zoomed;
        for (const auto& column : behaviours()) {
            if (findNotApplicable(row.name, column.name) || std::string(column.name) == "zoom")
                continue;
            const auto driver = row.make();
            ASSERT_TRUE(zoomOntoThePoints(*driver)) << row.name;
            const std::string problem = column.probe(*driver);
            EXPECT_TRUE(problem.empty()) << row.name << " / " << column.name << " zoomed in: " << problem;
        }
    }
    EXPECT_GE(zoomed, 5);
}
