// OnCardDragMarksTests.cpp -- what Edit Layout draws over a lane card while a control is dragged or nudged: one
// landing frame, its label on top of everything, no tooltip, and no offset badge or limit box left behind by an
// earlier nudge (bug kinds drop-target-unclear, hint-off-drop-point, layout-overlap). The chip that names the drop
// target also never covers another control's value box or caption (readout-covers-subject): every lane card's controls
// held over every lane, and the Filter's Pan under Mix. docs/layout/edit-layout-drop-target.md.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "OnCardTestHelpers.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardCells.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"
#include <set>

using namespace oncard_test;

namespace {

constexpr int kShift = juce::ModifierKeys::shiftModifier;
constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;

struct ThemeScope {
    explicit ThemeScope(const synth::theme::Theme& theme) {
        lnf.applyTheme(theme);
        juce::LookAndFeel::setDefaultLookAndFeel(&lnf);
    }
    ~ThemeScope() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }
    synth::theme::AppLookAndFeel lnf;
};

juce::Rectangle<float> drawnArea(const CardLayoutOutline& outline) {
    return outline.getOutlineArea().translated((float)outline.getX(),
                                               (float)(outline.getY() - CardLayoutOnCardEditor::kTabRoom));
}

std::vector<CardLayoutOutline*> outlinesOf(CardLayoutOnCardEditor& editor) {
    std::vector<CardLayoutOutline*> out;
    for (auto* child : editor.getChildren())
        if (auto* outline = dynamic_cast<CardLayoutOutline*>(child))
            out.push_back(outline);
    return out;
}

bool shown(const juce::Component* c) { return c != nullptr && c->isVisible() && c->getAlpha() > 0.0f; }

/** Pixels of the outline's own painting that are more than a shadow: a border, a wash's ring or the grip. */
int solidPixels(CardLayoutOutline& outline, float scale) {
    const auto image = outline.createComponentSnapshot(outline.getLocalBounds(), true, scale);
    int n = 0;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            n += image.getPixelAt(x, y).getAlpha() >= 128 ? 1 : 0;
    return n;
}

void expectOutlinesApart(CardLayoutOnCardEditor& editor, const CardLayoutOutline* except, const juce::String& when) {
    const auto outlines = outlinesOf(editor);
    for (size_t i = 0; i < outlines.size(); ++i)
        for (size_t k = i + 1; k < outlines.size(); ++k) {
            if (outlines[i] == except || outlines[k] == except || outlines[i]->isPassThrough() ||
                outlines[k]->isPassThrough())
                continue;
            EXPECT_FALSE(drawnArea(*outlines[i]).expanded(0.99f).intersects(drawnArea(*outlines[k])))
                << when << ": the outlines of " << outlines[i]->getParamId() << " and " << outlines[k]->getParamId()
                << " touch: " << drawnArea(*outlines[i]).toString() << " and " << drawnArea(*outlines[k]).toString();
        }
}

/** The moved control stays selected: its focus ring, which grows out from the outline, crosses no other outline. */
void expectFocusRingClear(CardLayoutOnCardEditor& editor, const juce::String& key, const juce::String& when) {
    auto* moved = editor.getOutlineForTest(key);
    if (moved == nullptr || moved->isPassThrough())
        return;
    const float grow =
        std::max(0.0f, synth::ui::focusRingThickness(synth::theme::themeOf(*moved)) - CardLayoutOutline::kStroke);
    for (auto* other : outlinesOf(editor))
        if (other != moved && !other->isPassThrough())
            EXPECT_FALSE(drawnArea(*moved).expanded(grow).intersects(drawnArea(*other)))
                << when << ": the ring of " << key << " crosses " << other->getParamId();
}

/** The state mid-drag with a lit slot. */
void expectOneFrameAndAReadableLabel(CardLayoutOnCardEditor& editor, CardLayoutOutline& dragged,
                                     const juce::String& when) {
    const auto frame = editor.getDropFrameForTest().toFloat();
    auto* chip = editor.findChildWithID("layoutDropChip");
    ASSERT_TRUE(shown(chip)) << when << ": no label for the landing frame";
    EXPECT_TRUE(editor.getLocalBounds().contains(chip->getBounds())) << when;
    EXPECT_EQ(editor.getIndexOfChildComponent(chip), editor.getNumChildComponents() - 1)
        << when << ": something paints over the label";
    for (const float scale : {1.0f, 2.0f})
        EXPECT_EQ(solidPixels(dragged, scale), 0) << when << ": a second frame is drawn on the landing frame";
    // Into the Out lane the lifted control keeps its full size until the release draws it as a small knob, so its frame
    // reaches over the knob below; every other lane keeps the frame clear.
    const bool intoOut = editor.getDropSlotNameForTest().startsWith("Out lane");
    for (auto* outline : outlinesOf(editor))
        if (!intoOut && outline != &dragged && !outline->isPassThrough())
            EXPECT_FALSE(drawnArea(*outline).intersects(frame))
                << when << ": the landing frame crosses " << outline->getParamId();
    expectOutlinesApart(editor, &dragged, when);
    EXPECT_TRUE(synth::ui::AppTooltipWindow::hoverTipsBlocked()) << when;
}

} // namespace

TEST(CardBodyOverlap, EveryLaneCardKeepsOneLandingFrameAndNoLeftoverMarksWhileAControlIsDraggedAndPlaced) {
    ModuleLibraryComponent library;
    auto types = library.getDraggableModuleNames();
    for (const char* extra : {"Amp Env", "Filter Env"})
        types.addIfNotAlreadyThere(extra);
    int drags = 0;
    int placed = 0;
    int adsrDrags = 0;
    int passThroughs = 0;
    const synth::theme::ThemeManager themes;
    ASSERT_GE(themes.getThemes().size(), 4u) << "the four built-in themes";
    for (const auto& theme : themes.getThemes()) {
        ThemeScope scope(theme);
        for (const auto& type : types) {
            OnCardRig rig;
            auto processor = synth::AIStateMapper::createModule(type);
            if (processor == nullptr)
                continue;
            const auto id = rig.add(std::move(processor), 200, 200);
            auto* editor = rig.openOnCard(id);
            if (editor == nullptr)
                continue;
            juce::StringArray keys;
            for (auto* outline : outlinesOf(*editor))
                if (outline->isLane() && !outline->isPanelOnly() && !outline->isPassThrough())
                    keys.add(outline->getParamId());
            for (const auto& key : keys) {
                const auto context = theme.name + " / " + type + " / " + key;
                expectOutlinesApart(*editor, nullptr, context + " at rest");
                // The ADSR's Sync switch lies inside Atk's outline: unfocused, it adds no line of its own.
                for (auto* passing : outlinesOf(*editor))
                    if (passing->isPassThrough() && !passing->hasKeyboardFocus(false)) {
                        EXPECT_EQ(solidPixels(*passing, 2.0f), 0) << context << ": a second frame around Sync";
                        ++passThroughs;
                    }
                // Place it by keys and put it back: nothing of the placement may stay behind.
                const auto before = editor->getCellRectForTest(key);
                for (const int code : {juce::KeyPress::downKey, juce::KeyPress::leftKey}) {
                    editor->getOutlineForTest(key)->keyPressed(juce::KeyPress(code, juce::ModifierKeys(kShiftAlt), 0));
                }
                editor->flushNudgeForTest();
                editor->runQueuedSyncForTest();
                placed += editor->getCellRectForTest(key) != before ? 1 : 0;
                editor->getOutlineForTest(key)->keyPressed(juce::KeyPress('0', juce::ModifierKeys(kShiftAlt), 0));
                editor->runQueuedSyncForTest();
                expectOutlinesApart(*editor, nullptr, context + " back at its slot");

                auto* outline = editor->getOutlineForTest(key);
                const auto start = editor->getCellRectForTest(key);
                Pointer p(*editor, key);
                p.moveBy({4, 4});
                for (const auto by : {juce::Point<int>(start.getWidth(), 0), juce::Point<int>(-2 * start.getWidth(), 0),
                                      juce::Point<int>(0, 30)}) {
                    p.moveBy(by);
                    if (editor->getDropSlotForTest().isEmpty())
                        continue;
                    expectOneFrameAndAReadableLabel(*editor, *outline, context + " mid-drag " + by.toString());
                    ++drags;
                    adsrDrags += type == "ADSR" ? 1 : 0;
                }
                outline->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
                editor->finishMotionForTest();
                p.release();
                EXPECT_FALSE(shown(editor->findChildWithID("layoutDropChip"))) << context << " after Esc";
                EXPECT_FALSE(synth::ui::AppTooltipWindow::hoverTipsBlocked()) << context;
                EXPECT_GT(solidPixels(*outline, 1.0f), 0) << context << ": the outline is back";
            }
        }
    }
    EXPECT_GT(drags, 200);
    EXPECT_GT(placed, 100);
    EXPECT_GT(adsrDrags, 20) << "the lane ADSR is swept";
    EXPECT_GT(passThroughs, 0) << "the ADSR's Sync outline is swept";
}

// A committed move, not only the hover: every lane card, control and the slots the pointer reaches in every lane, then
// Alt+arrows. Shift-placed controls may overlap on purpose and are not swept here. Every card is swept in the first
// theme; the other themes sweep the cards with a captionless control (a pill), whose outline is the odd one out.
TEST(CardBodyOverlap, EveryLaneCardKeepsItsOutlinesApartAfterADropUndoRedoAndAltArrows) {
    ModuleLibraryComponent library;
    auto types = library.getDraggableModuleNames();
    for (const char* extra : {"Amp Env", "Filter Env"})
        types.addIfNotAlreadyThere(extra);
    int drops = 0;
    int keyMoves = 0;
    const synth::theme::ThemeManager themes;
    for (const auto& theme : themes.getThemes()) {
        ThemeScope scope(theme);
        for (const auto& type : types) {
            OnCardRig rig;
            auto processor = synth::AIStateMapper::createModule(type);
            if (processor == nullptr)
                continue;
            const auto id = rig.add(std::move(processor), 200, 200);
            auto* editor = rig.openOnCard(id);
            if (editor == nullptr)
                continue;
            const auto settle = [&] {
                editor->finishMotionForTest();
                editor->runQueuedSyncForTest();
            };
            const auto outlines = outlinesOf(*editor);
            if (theme.name != themes.getThemes().front().name &&
                std::none_of(outlines.begin(), outlines.end(), [](const CardLayoutOutline* o) {
                    return o->isLane() && !o->isPassThrough() && o->getCaptionText().isEmpty();
                }))
                continue;
            juce::StringArray keys;
            for (auto* outline : outlinesOf(*editor))
                if (outline->isLane() && !outline->isPanelOnly() && !outline->isPassThrough())
                    keys.add(outline->getParamId());
            for (const auto& key : keys) {
                const auto context = theme.name + " / " + type + " / " + key;
                std::set<std::pair<int, int>> seen;
                const int width = editor->getWidth();
                for (int x = 20; x < width; x += 60) {
                    for (int y = 40; y < editor->getHeight(); y += 40) {
                        auto* outline = editor->getOutlineForTest(key);
                        if (outline == nullptr)
                            break;
                        const auto from = outline->getBounds().getCentre();
                        Pointer p(*editor, key);
                        p.moveBy(juce::Point<int>(x, y) - from);
                        const std::pair<int, int> spot{editor->getLaneDropSectionForTest(),
                                                       editor->getLaneDropSlotForTest()};
                        if (spot.first < 0 || !seen.insert(spot).second) {
                            outline->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
                            editor->finishMotionForTest();
                            p.release();
                            continue;
                        }
                        const auto where =
                            context + " to " + juce::String(spot.first) + "/" + juce::String(spot.second);
                        expectOutlinesApart(*editor, outline, where + " hover");
                        const bool couldUndo = rig.canvas.undo.canUndo();
                        p.release();
                        settle();
                        expectOutlinesApart(*editor, nullptr, where + " dropped");
                        expectFocusRingClear(*editor, key, where + " dropped");
                        ++drops;
                        if (!couldUndo && rig.canvas.undo.canUndo()) {
                            rig.canvas.undo.undo();
                            settle();
                            expectOutlinesApart(*editor, nullptr, where + " undone");
                            rig.canvas.undo.redo();
                            settle();
                            expectOutlinesApart(*editor, nullptr, where + " redone");
                            rig.canvas.undo.undo();
                            settle();
                        }
                    }
                }
                for (const int code : {juce::KeyPress::rightKey, juce::KeyPress::downKey, juce::KeyPress::leftKey,
                                       juce::KeyPress::upKey})
                    for (int step = 0; step < 3; ++step) {
                        auto* outline = editor->getOutlineForTest(key);
                        if (outline == nullptr)
                            break;
                        outline->keyPressed(
                            juce::KeyPress(code, juce::ModifierKeys(juce::ModifierKeys::altModifier), 0));
                        settle();
                        expectOutlinesApart(*editor, nullptr, context + " after Alt+arrow " + juce::String(code));
                        ++keyMoves;
                    }
                while (rig.canvas.undo.canUndo()) {
                    rig.canvas.undo.undo();
                    settle();
                }
            }
        }
    }
    EXPECT_GT(drops, 200);
    EXPECT_GT(keyMoves, 100);
}

TEST(OnCardDragMarks, TheLandingLabelFadesInAndOutAndLandsAtOnceWithoutMotion) {
    using synth::ui::AnimationMode;
    struct ModeScope {
        const AnimationMode before = synth::ui::animationMode();
        ~ModeScope() { synth::ui::setAnimationMode(before); }
    } restore;
    for (const auto mode : {AnimationMode::full, AnimationMode::reduced, AnimationMode::off}) {
        const bool moves = mode == AnimationMode::full;
        const auto context = synth::ui::animationModeToString(mode);
        OnCardRig rig;
        const auto id = rig.add(synth::AIStateMapper::createModule("Delay"), 200, 200);
        auto* editor = rig.openOnCard(id);
        ASSERT_NE(editor, nullptr);
        synth::ui::setAnimationMode(mode);
        editor->setForceAnimateForTest(true);
        Pointer p(*editor, "feedback");
        p.moveBy({-editor->getCellRectForTest("feedback").getWidth(), 0});
        auto* chip = editor->findChildWithID("layoutDropChip");
        ASSERT_NE(chip, nullptr);
        ASSERT_FALSE(editor->getDropSlotForTest().isEmpty()) << context;
        if (moves) {
            editor->applyDragFadeFrameForTest(0.5f);
            EXPECT_TRUE(shown(chip));
            EXPECT_LT(chip->getAlpha(), 1.0f) << "the label fades in";
            editor->applyDragFadeFrameForTest(1.0f);
        }
        EXPECT_TRUE(shown(chip)) << context;
        EXPECT_FLOAT_EQ(chip->getAlpha(), 1.0f) << context;

        editor->getOutlineForTest("feedback")->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        if (moves) {
            editor->applyDragFadeFrameForTest(0.5f);
            EXPECT_TRUE(shown(chip)) << "the label does not pop away";
            EXPECT_GT(chip->getAlpha(), 0.0f);
            EXPECT_LT(chip->getAlpha(), 1.0f);
            editor->applyDragFadeFrameForTest(1.0f);
        }
        EXPECT_FALSE(shown(chip)) << context;
        p.release();
    }
}

namespace {

struct Covered {
    juce::String what;
    juce::Rectangle<int> rect; // card pixels
};

// What must stay readable while `dragged` is held: every other control's value box (the whole widget for one without)
// and caption words.
std::vector<Covered> readouts(ModuleComponent& card, const juce::String& dragged) {
    std::vector<Covered> out;
    for (const auto& cell : synth::ui::collectCells(card)) {
        if (std::find(cell.paramIds.begin(), cell.paramIds.end(), dragged) != cell.paramIds.end())
            continue;
        if (auto* label = dynamic_cast<juce::Label*>(cell.label.getComponent()))
            out.push_back({cell.key + " caption", synth::ui::captionTextRect(*label).getSmallestIntegerContainer()});
        auto* widget = cell.widget.getComponent();
        if (widget == nullptr)
            continue;
        juce::Rectangle<int> box = widget->getBounds();
        if (auto* slider = dynamic_cast<juce::Slider*>(widget))
            for (auto* child : slider->getChildren())
                if (auto* value = dynamic_cast<juce::Label*>(child))
                    box = value->getBounds().translated(slider->getX(), slider->getY());
        out.push_back({cell.key + " value", box});
    }
    return out;
}

// The chips' overlaps with what must stay readable; empty when the chip is not shown.
juce::StringArray chipOverlaps(CardLayoutOnCardEditor& editor, ModuleComponent& card, const juce::String& dragged) {
    juce::StringArray bad;
    auto* chip = editor.findChildWithID("layoutDropChip");
    if (chip == nullptr || !chip->isVisible())
        return bad;
    const auto area = card.getLocalArea(&editor, chip->getBounds());
    for (const auto& r : readouts(card, dragged))
        if (r.rect.intersects(area))
            bad.add(r.what + " " + r.rect.toString() + " under the chip " + area.toString());
    return bad;
}

juce::StringArray moduleTypes() {
    ModuleLibraryComponent library;
    auto types = library.getDraggableModuleNames();
    for (const char* extra : {"Amp Env", "Filter Env"})
        types.addIfNotAlreadyThere(extra);
    return types;
}

} // namespace

TEST(OnCardDropChip, NeverCoversAValueOrCaptionOnAnyLaneTargetOfAnyCard) {
    int shown = 0;
    for (const auto& type : moduleTypes()) {
        OnCardRig rig;
        auto processor = synth::AIStateMapper::createModule(type);
        if (processor == nullptr)
            continue;
        const auto id = rig.add(std::move(processor), 200, 200);
        auto* editor = rig.openOnCard(id);
        if (editor == nullptr)
            continue;
        juce::StringArray keys;
        for (const auto& cell : synth::ui::collectCells(*rig.card(id)))
            if (auto* outline = editor->getOutlineForTest(cell.key);
                outline != nullptr && outline->isLane() && !outline->isPanelOnly() && !outline->isPassThrough())
                keys.add(cell.key);
        for (const auto& key : keys) {
            auto& card = *rig.card(id);
            const auto view =
                synth::cardbody::laneGridView(card.getCardBody()->getPlan(), card.bodyGeometry().contentW);
            auto* outline = editor->getOutlineForTest(key);
            const auto home = outline->getBounds().getCentre();
            Pointer p(*editor, key);
            p.moveBy({4, 4});
            // Every lane, at the height of every cell that stands anywhere in the grid.
            for (const auto& slot : view.slots)
                for (const auto& other : synth::ui::collectCells(card)) {
                    const auto at = editor->getLocalPoint(
                        &card,
                        juce::Point<int>(slot.getCentreX(), other.rect.getCentreY() + other.rect.getHeight() / 2));
                    p.moveTo(at);
                    if (editor->getDropSlotForTest().isEmpty())
                        continue;
                    ++shown;
                    const auto bad = chipOverlaps(*editor, card, key);
                    EXPECT_TRUE(bad.isEmpty())
                        << type << " / " << key << " at " << at.toString() << ": " << bad.joinIntoString("; ");
                }
            p.moveTo(home);
            outline->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
            editor->finishMotionForTest();
            p.release();
        }
    }
    EXPECT_GT(shown, 500) << "the sweep reached the lanes";
}

// Regression test for FRO2952: the "Motion lane" chip hid Mix's value while Pan was held under it.
TEST(OnCardDropChip, PanHeldUnderMixInTheFilterMotionLaneLeavesMixReadable) {
    OnCardRig rig;
    const auto id = rig.add(synth::AIStateMapper::createModule("Filter"), 200, 200);
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    const auto dragOnto = [&](const juce::String& control) {
        return editor->getOutlineForTest("keyTrack")->getBounds().getCentre() -
               editor->getOutlineForTest(control)->getBounds().getCentre();
    };
    {
        Pointer p(*editor, "mix");
        p.moveBy(dragOnto("mix"));
        p.release();
        editor->runQueuedSyncForTest();
    }
    Pointer p(*editor, "pan");
    const auto mix = editor->getCellRectForTest("mix");
    p.moveTo(editor->getLocalPoint(rig.card(id), juce::Point<int>(mix.getCentreX(), mix.getBottom() + 20)));
    ASSERT_FALSE(editor->getDropSlotForTest().isEmpty());
    const auto slot = editor->getDropSlotForTest();
    ASSERT_GT(slot.getCentreY(), mix.getCentreY()) << "Pan is held under Mix";
    ASSERT_LT(std::abs(slot.getCentreX() - mix.getCentreX()), mix.getWidth());
    const auto bad = chipOverlaps(*editor, *rig.card(id), "pan");
    EXPECT_TRUE(bad.isEmpty()) << bad.joinIntoString("; ");
    editor->getOutlineForTest("pan")->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    p.release();
}
