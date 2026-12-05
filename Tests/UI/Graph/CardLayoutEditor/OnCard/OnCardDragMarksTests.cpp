// OnCardDragMarksTests.cpp -- what Edit Layout draws over a lane card while a control is dragged or nudged: one
// landing frame, its label on top of everything, no tooltip, and no offset badge or limit box left behind by an
// earlier nudge (bug kinds drop-target-unclear, hint-off-drop-point, layout-overlap).

#include "AI/AIStateMapper/AIStateMapper.h"
#include "OnCardTestHelpers.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"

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
            EXPECT_FALSE(drawnArea(*outlines[i]).intersects(drawnArea(*outlines[k])))
                << when << ": the outlines of " << outlines[i]->getParamId() << " and " << outlines[k]->getParamId()
                << " touch";
        }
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
    EXPECT_FALSE(shown(editor.findChildWithID("layoutNudgeBadge"))) << when << ": a nudge badge is left over";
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

TEST(CardBodyOverlap, EveryLaneCardKeepsOneLandingFrameAndNoLeftoverMarksWhileAControlIsDraggedAndNudged) {
    ModuleLibraryComponent library;
    auto types = library.getDraggableModuleNames();
    for (const char* extra : {"Amp Env", "Filter Env"})
        types.addIfNotAlreadyThere(extra);
    int drags = 0;
    int nudges = 0;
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
                // Nudge it by keys, so there are marks to leave behind.
                editor->getOutlineForTest(key)->keyPressed(
                    juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys(kShiftAlt), 0));
                editor->flushNudgeForTest();
                editor->runQueuedSyncForTest();
                nudges += shown(editor->findChildWithID("layoutNudgeBadge")) ? 1 : 0;
                expectOutlinesApart(*editor, nullptr, context + " after a nudge");

                auto* outline = editor->getOutlineForTest(key);
                const auto start = editor->getCellRectForTest(key);
                Pointer p(*editor, key);
                p.moveBy({4, 4});
                EXPECT_FALSE(shown(editor->findChildWithID("layoutNudgeBadge")))
                    << context << ": the badge stays behind a move drag";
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
                EXPECT_FALSE(shown(editor->findChildWithID("layoutNudgeBadge"))) << context << " after Esc";
                EXPECT_FALSE(synth::ui::AppTooltipWindow::hoverTipsBlocked()) << context;
                EXPECT_GT(solidPixels(*outline, 1.0f), 0) << context << ": the outline is back";
            }
        }
    }
    EXPECT_GT(drags, 200);
    EXPECT_GT(nudges, 100);
    EXPECT_GT(adsrDrags, 20) << "the lane ADSR is swept";
    EXPECT_GT(passThroughs, 0) << "the ADSR's Sync outline is swept";
}

TEST(OnCardDragMarks, AShiftDragsBadgeAndLimitBoxDoNotStayWhenTheControlIsThenDragged) {
    OnCardRig rig;
    const auto id = rig.add(synth::AIStateMapper::createModule("Delay"), 200, 200);
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    {
        const synth::ui::ScopedSyntheticModifiers held{juce::ModifierKeys(kShift)};
        Pointer p(*editor, "feedback");
        p.moveBy({-400, -400}, kShift);
        p.release();
    }
    editor->runQueuedSyncForTest();
    ASSERT_TRUE(shown(editor->findChildWithID("layoutNudgeBadge")));
    Pointer p(*editor, "feedback");
    EXPECT_TRUE(shown(editor->findChildWithID("layoutNudgeBadge"))) << "a press alone keeps it";
    p.moveBy({-editor->getCellRectForTest("feedback").getWidth(), 0});
    EXPECT_FALSE(shown(editor->findChildWithID("layoutNudgeBadge")));
    EXPECT_TRUE(editor->getNudgeLimitForTest().isEmpty());
    p.release();
}

TEST(OnCardDragMarks, TheMarksFadeOutAndTheLandingLabelFadesInAndBothLandAtOnceWithoutMotion) {
    using synth::ui::AnimationMode;
    struct ModeScope {
        const AnimationMode before = synth::ui::animationMode();
        ~ModeScope() { synth::ui::setAnimationMode(before); }
    } restore;
    for (const auto mode : {AnimationMode::full, AnimationMode::reduced, AnimationMode::off}) {
        const bool moves = mode == AnimationMode::full;
        const auto context = synth::ui::animationModeToString(mode);
        synth::ui::setAnimationMode(AnimationMode::off); // the nudge's own fade-in lands before the drag
        OnCardRig rig;
        const auto id = rig.add(synth::AIStateMapper::createModule("Delay"), 200, 200);
        auto* editor = rig.openOnCard(id);
        ASSERT_NE(editor, nullptr);
        editor->getOutlineForTest("feedback")
            ->keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys(kShiftAlt), 0));
        editor->flushNudgeForTest();
        editor->runQueuedSyncForTest();
        auto* badge = editor->findChildWithID("layoutNudgeBadge");
        ASSERT_TRUE(shown(badge)) << context;

        synth::ui::setAnimationMode(mode);
        editor->setForceAnimateForTest(true);
        Pointer p(*editor, "feedback");
        p.moveBy({-editor->getCellRectForTest("feedback").getWidth(), 0});
        auto* chip = editor->findChildWithID("layoutDropChip");
        ASSERT_NE(chip, nullptr);
        ASSERT_FALSE(editor->getDropSlotForTest().isEmpty()) << context;
        if (moves) {
            EXPECT_TRUE(shown(badge)) << "the badge does not pop away";
            EXPECT_FLOAT_EQ(badge->getAlpha(), 1.0f);
            editor->applyMarksFadeFrameForTest(0.5f);
            editor->applyDragFadeFrameForTest(0.5f);
            EXPECT_GT(badge->getAlpha(), 0.0f);
            EXPECT_LT(badge->getAlpha(), 1.0f);
            EXPECT_TRUE(shown(chip));
            EXPECT_LT(chip->getAlpha(), 1.0f) << "the label fades in";
            editor->applyMarksFadeFrameForTest(1.0f);
            editor->applyDragFadeFrameForTest(1.0f);
        }
        EXPECT_FALSE(shown(badge)) << context;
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
