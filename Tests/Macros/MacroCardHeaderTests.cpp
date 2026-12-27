// MacroCardHeaderTests.cpp
//
// The folded macro card's header (Source/UI/Macros/MacroCardComponent/MacroCardHeader.cpp) and the panel under it: two
// matching chips, bypass and mute dots that move nothing, jacks right under the title strip and no band left empty in
// the macro's colour. docs/layout/macro-cards.md#the-header.

#include "MacroFaceRig.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLayoutWalk.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/JackInset.h"
#include "UI/Graph/MacroFoldAnimator/MacroFoldAnimator.h"
#include "UI/Macros/MacroCardComponent/MacroCardHeader.h"

using namespace macro_face_test;
using namespace synth::test::theme_sweep;

namespace {

juce::MouseEvent pressOn(juce::Component& comp, juce::Point<float> at, juce::ModifierKeys mods) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(),
            at,
            mods,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            &comp,
            &comp,
            now,
            at,
            now,
            1,
            false};
}

void click(juce::Button& button) {
    ASSERT_TRUE(button.onClick != nullptr);
    button.onClick();
}

// The project's one macro with its ports replaced by `inputs` audio inlets (the last one MIDI when there are five) and
// one outlet.
void setPorts(FaceRig& rig, int inputs, int outputs) {
    auto& controller = rig.editor.getMacroController();
    while (!rig.macro().ports.empty()) {
        const auto before = rig.macro().ports.size();
        controller.deleteBottomMacroPort(rig.macroId, rig.macro().ports.front().isInput);
        ASSERT_LT(rig.macro().ports.size(), before);
    }
    for (int i = 0; i < inputs; ++i)
        controller.addMacroPort(rig.macroId, true, i == 4 ? synth::MacroPortKind::Midi : synth::MacroPortKind::AudioCV,
                                MacroPortShape::Mono, 1, "In " + juce::String(i + 1));
    for (int i = 0; i < outputs; ++i)
        controller.addMacroPort(rig.macroId, false, synth::MacroPortKind::AudioCV, MacroPortShape::Mono, 1,
                                "Out " + juce::String(i + 1));
    rig.editor.updateComponents();
}

bool near(juce::Colour a, juce::Colour b) {
    return std::abs(a.getRed() - b.getRed()) < 6 && std::abs(a.getGreen() - b.getGreen()) < 6 &&
           std::abs(a.getBlue() - b.getBlue()) < 6;
}

} // namespace

// Regression test for FRO3219: the pencil was a chip and the arrow beside it a bare smaller glyph on another line.
TEST(MacroCardHeader, ThePencilAndTheFoldArrowAreTheSameChipSideBySide) {
    FaceRig rig(true);
    auto& controller = rig.editor.getMacroController();
    for (const double width : synth::MacroFace::kWidthSteps) {
        SCOPED_TRACE(width);
        auto face = *rig.macro().face;
        face.widthStep = width;
        controller.setMacroFace(rig.macroId, face);
        auto* card = rig.card();
        const auto fold = card->getFoldButton()->getBounds();
        const auto edit = card->getEditButton()->getBounds();
        EXPECT_EQ(fold.getWidth(), edit.getWidth());
        EXPECT_EQ(fold.getHeight(), edit.getHeight());
        EXPECT_EQ(fold.getCentreY(), edit.getCentreY());
        EXPECT_EQ(fold.getCentreY(), card->titleStrip() / 2) << "centred on the title strip";
        EXPECT_EQ(fold.getX() - edit.getX(), 24);
        EXPECT_TRUE(card->getLocalBounds().contains(fold));

        for (const bool on : {true, false}) {
            controller.setMacroBypassed(rig.macroId, on);
            controller.setMacroMuted(rig.macroId, on);
            EXPECT_EQ(card->getFoldButton()->getBounds(), fold) << "a lit dot moves nothing";
            EXPECT_EQ(card->getEditButton()->getBounds(), edit);
        }
        const auto chip = synth::ui::cardChipIn(edit);
        EXPECT_LT(card->getToggleBadgeBoundsForTest(true).getRight(), chip.getX());
        EXPECT_LT(card->getToggleBadgeBoundsForTest(false).getRight(), card->getToggleBadgeBoundsForTest(true).getX());
        EXPECT_FLOAT_EQ(card->getToggleBadgeBoundsForTest(true).getCentreY(), chip.getCentreY());
    }
}

TEST(MacroCardHeader, TheTwoChipsPaintTheSameSurfaceInEveryTheme) {
    for (const auto& theme : sweepThemes()) {
        SCOPED_TRACE(theme.id.toRawUTF8());
        synth::theme::AppLookAndFeel lnf;
        lnf.applyTheme(theme);
        FaceRig rig(true);
        rig.editor.setLookAndFeel(&lnf);
        auto* card = rig.card();
        const auto image = renderToImage(*card);
        const auto at = [&](juce::Button* b) {
            const auto chip = synth::ui::cardChipIn(b->getBounds()).toNearestInt();
            return image.getPixelAt(chip.getX() + 3, chip.getCentreY());
        };
        EXPECT_TRUE(near(at(card->getFoldButton()), at(card->getEditButton())));
        rig.editor.setLookAndFeel(nullptr);
    }
}

// A glass theme's surface is translucent, and in Neon the macro's colour came through the whole panel.
TEST(MacroCardHeader, ThePanelIsTheSameColourWhateverTheMacrosInEveryTheme) {
    for (const auto& theme : sweepThemes()) {
        SCOPED_TRACE(theme.id.toRawUTF8());
        synth::theme::AppLookAndFeel lnf;
        lnf.applyTheme(theme);
        FaceRig rig(true);
        rig.editor.setLookAndFeel(&lnf);
        for (const auto colour : {juce::Colour(0xff5a7dff), juce::Colour(0xff00aa44), juce::Colour(0xffffffff)}) {
            rig.editor.getMacroController().setMacroColour(rig.macroId, colour);
            const auto image = renderToImage(*rig.card());
            const auto at = image.getPixelAt(rig.card()->getWidth() / 2, rig.card()->titleStrip() + 3);
            EXPECT_TRUE(near(at, synth::theme::windowBackgroundFor(theme))) << at.toString();
        }
        rig.editor.setLookAndFeel(nullptr);
    }
}

// A module card draws its waveform glyphs again on a theme switch; a face kept the first theme's, near-white on
// Daylight.
TEST(MacroCardHeader, AFacesWaveformGlyphsTakeTheThemeOnASwitchAndThePickStays) {
    using synth::theme::Icon;
    const auto drawn = [](const juce::Drawable& icon) {
        juce::Image image(juce::Image::ARGB, 24, 24, true);
        juce::Graphics g(image);
        icon.drawWithin(g, {0.0f, 0.0f, 24.0f, 24.0f}, juce::RectanglePlacement::centred, 1.0f);
        return image;
    };
    FaceRig rig(true);
    juce::ComboBox* waveform = nullptr;
    for (const auto& item : rig.card()->getFaceBody()->getPlan().items)
        if (auto* combo = dynamic_cast<juce::ComboBox*>(item.widget);
            combo != nullptr && combo->getItemText(2) == "Saw")
            waveform = combo;
    ASSERT_NE(waveform, nullptr);
    waveform->setSelectedId(3, juce::sendNotificationSync);
    const int serial = rig.undo.getEditSerial();
    for (const auto& theme : sweepThemes()) {
        SCOPED_TRACE(theme.id.toRawUTF8());
        synth::theme::AppLookAndFeel lnf;
        lnf.applyTheme(theme);
        rig.editor.setLookAndFeel(&lnf);
        const Icon icons[] = {Icon::WaveformSine, Icon::WaveformSquare, Icon::WaveformSaw, Icon::WaveformTriangle};
        int at = 0;
        for (juce::PopupMenu::MenuItemIterator it(*waveform->getRootMenu(), false); it.next(); ++at) {
            ASSERT_LT(at, 4);
            ASSERT_NE(it.getItem().image, nullptr);
            const auto wanted = lnf.getIcon(icons[at]);
            ASSERT_NE(wanted, nullptr);
            const auto got = drawn(*it.getItem().image), want = drawn(*wanted);
            for (int y = 0; y < 24; ++y)
                for (int x = 0; x < 24; ++x)
                    ASSERT_EQ(got.getPixelAt(x, y), want.getPixelAt(x, y)) << at << " at " << x << "," << y;
        }
        EXPECT_EQ(at, 4);
        EXPECT_EQ(waveform->getSelectedId(), 3);
        rig.editor.setLookAndFeel(nullptr);
    }
    EXPECT_EQ(rig.undo.getEditSerial(), serial) << "a theme switch is no edit";
}

TEST(MacroCardHeader, TheArrowOpensTheMacroInOneUndoStepAndTheOpenBorderHasItInTheSameCorner) {
    for (const bool faced : {true, false}) {
        SCOPED_TRACE(faced ? "faced" : "plain");
        FaceRig rig(faced);
        auto* card = rig.card();
        const auto chip = synth::ui::cardChipIn(card->getFoldButton()->getBounds());
        const auto fromCorner =
            juce::Point<float>((float)card->getWidth() - chip.getCentreX(), chip.getCentreY()).roundToInt();
        const int serial = rig.undo.getEditSerial();
        click(*card->getFoldButton());
        EXPECT_FALSE(rig.macro().collapsed);
        EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);

        auto& controller = rig.editor.getMacroController();
        const auto hull = rig.editor.paintedMacroHullBounds(rig.macroId);
        const auto open = controller.macroCollapseButtonBounds(rig.macroId);
        EXPECT_EQ(open.getWidth(), synth::ui::kCardChipSide);
        EXPECT_EQ(juce::Point<int>(hull.getRight() - open.getCentreX(), open.getCentreY() - hull.getY()), fromCorner);
        EXPECT_EQ(controller.macroCollapseButtonAt(open.getCentre()), rig.macroId);
    }
}

TEST(MacroCardHeader, ARightPressOnAChipOpensTheCardsMenuAndNothingElse) {
    FaceRig rig(true);
    auto* card = rig.card();
    for (juce::Component* button : {card->getFoldButton(), card->getEditButton()}) { // a Button's own are protected
        int menus = 0;
        card->setShowContextMenuHookForTest([&](juce::PopupMenu&) { ++menus; });
        const auto event = pressOn(*button, button->getLocalBounds().getCentre().toFloat(),
                                   juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier));
        button->mouseDown(event);
        button->mouseUp(event);
        EXPECT_EQ(menus, 1);
        EXPECT_TRUE(rig.macro().collapsed);
        EXPECT_EQ(rig.onCard(), nullptr);
    }
}

TEST(MacroCardHeader, ANameTooLongIsCutBeforeTheDotsAndReadWholeOnHover) {
    FaceRig rig(true);
    const juce::String name = "A Really Rather Long Descriptive Macro Name For One Card That Never Ends";
    auto* card = rig.card();
    const auto jacks = rig.editor.getMacroController().macroCardPortLayout(rig.macroId);
    const auto size = card->getBounds();
    rig.editor.getMacroController().renameMacro(rig.macroId, name);
    card = rig.card();
    EXPECT_EQ(card->getBounds(), size);
    const auto after = rig.editor.getMacroController().macroCardPortLayout(rig.macroId);
    ASSERT_EQ(after.size(), jacks.size());
    for (size_t i = 0; i < jacks.size(); ++i)
        EXPECT_EQ(after[i].jackPos, jacks[i].jackPos) << "a rename moves no jack";
    const auto row = card->getTitleRowBoundsForTest();
    EXPECT_LE((float)row.getRight(), card->getToggleBadgeBoundsForTest(false).getX());
    card->mouseMove(pressOn(*card, row.getCentre().toFloat(), {}));
    EXPECT_EQ(card->getTooltip(), name);
}

// Bug kind empty-reserved-band: the header kept a band of the macro's colour free for jacks that were drawn lower, so
// a folded card opened with an empty coloured strip. Under the title strip only the thin frame keeps the colour, at
// every port count and in every theme, and the first jack stands a jack inset under the strip.
TEST(MacroCardHeader, NoEmptyBandOfTheMacrosColourUnderTheTitleStrip) {
    const auto pick = juce::Colour(0xffff00c8); // no theme uses it
    for (const auto& theme : sweepThemes()) {
        if (isDepthVariant(theme))
            continue;
        for (const int ports : {0, 1, 2, 5}) {
            SCOPED_TRACE(theme.id.toStdString() + ", ports " + std::to_string(ports));
            synth::theme::AppLookAndFeel lnf;
            lnf.applyTheme(theme);
            FaceRig rig(true);
            rig.editor.setLookAndFeel(&lnf);
            setPorts(rig, ports, ports > 0 ? 1 : 0);
            rig.editor.getMacroController().setMacroColour(rig.macroId, pick);
            auto* card = rig.card();
            ASSERT_TRUE(card->isShowingFace());
            const auto image = renderToImage(*card);
            ASSERT_TRUE(near(image.getPixelAt(card->getWidth() / 2, 5), pick)) << "the strip has the macro's colour";
            constexpr int kCorner = macro_face::kPanelRadius;
            const auto inside = card->getLocalBounds()
                                    .withTrimmedTop(card->titleStrip() + 1)
                                    .reduced(macro_face::kBandInset + 1, 0)
                                    .withTrimmedBottom(macro_face::kBandInset + 1);
            int coloured = 0;
            for (int y = inside.getY(); y < inside.getBottom(); ++y)
                for (int x = inside.getX(); x < inside.getRight(); ++x) {
                    const bool corner = (x < inside.getX() + kCorner || x >= inside.getRight() - kCorner) &&
                                        (y < inside.getY() + kCorner || y >= inside.getBottom() - kCorner);
                    coloured += !corner && near(image.getPixelAt(x, y), pick) ? 1 : 0;
                }
            EXPECT_EQ(coloured, 0);

            int firstRows = 0;
            for (const auto& port : rig.editor.getMacroController().macroCardPortLayout(rig.macroId)) {
                EXPECT_EQ(port.jackPos.x, synth::ui::jackCentreX(card->getWidth(), port.isInput));
                EXPECT_EQ(port.jackPos.y, card->titleStrip() + macro_face::kFirstJack + port.row * 20);
                firstRows += port.row == 0 ? 1 : 0;
                const auto anchor = rig.editor.getMacroController().collapsedCardJackAnchor(
                    rig.editor.getMacroController().resolveMemberNodeId(port.nodeUuid), std::max(0, port.visibleJack),
                    port.isInput);
                ASSERT_TRUE(anchor.has_value());
                EXPECT_EQ(anchor->toInt(), card->getPosition() + port.jackPos) << "the cable ends on the dot";
            }
            EXPECT_EQ(firstRows, ports > 0 ? 2 : 0);
            rig.editor.setLookAndFeel(nullptr);
        }
    }
}

// Bug kind reserved-room-off-centre: Poly had a row of its own under a body whose last line had a free column.
TEST(MacroCardHeader, PolyTakesTheFreeEndOfTheLastLineOrALineOfItsOwn) {
    for (const double width : synth::MacroFace::kWidthSteps) {
        SCOPED_TRACE(width);
        FaceRig rig(kWobbleBass);
        rig.editor.getMacroController().setMacroFace(rig.macroId, [&] {
            auto* open = rig.open();
            EXPECT_NE(open, nullptr);
            auto face = *rig.macro().shownFace();
            open->cancel();
            face.widthStep = width;
            return face;
        }());
        auto* card = rig.card();
        ASSERT_TRUE(card->isShowingFace());
        auto* poly = card->getPolyPill();
        ASSERT_NE(poly, nullptr);
        ASSERT_TRUE(poly->isVisible());
        EXPECT_EQ(card->getWidth() - poly->getRight(), synth::cardbody::kContentMargin) << "at the right margin";
        EXPECT_EQ(card->getHeight() - poly->getBottom(), synth::cardbody::kBottomPadding) << "nothing left under it";
        for (auto* child : card->getChildren())
            if (child != poly && child->isVisible() && !child->getBounds().isEmpty())
                EXPECT_FALSE(child->getBounds().intersects(poly->getBounds())) << child->getComponentID();
    }
}

// The arrow turns with the border between the closed card and the open macro, and never leaves its corner.
TEST(MacroCardHeader, TheArrowRidesTheFoldBothWaysWithoutAJump) {
    FaceRig rig(kWobbleBass, {}, false);
    rig.editor.getCardGlideForTest().setForceAnimateForTest(true);
    auto& fold = rig.editor.getCardGlideForTest().fold();
    click(*rig.card()->getFoldButton());
    ASSERT_TRUE(fold.isLive());
    float last = -1.0f;
    for (double ms = 0.0; ms < fold.totalMs(); ms += 16.0) {
        fold.applyAtMs(ms);
        const auto open = fold.opennessFor(rig.macroId);
        if (!open.has_value())
            break;
        EXPECT_GE(*open, last) << "at " << ms;
        if (last < 0.0f)
            EXPECT_NEAR(*open, 0.0f, 0.01f) << "it starts as the closed card's arrow";
        last = *open;
        const auto hull = rig.editor.paintedMacroHullBounds(rig.macroId);
        const auto chip = rig.editor.getMacroController().macroCollapseButtonBounds(rig.macroId);
        EXPECT_NEAR(hull.getRight() - chip.getCentreX(), 21, 1);
        EXPECT_NEAR(chip.getCentreY() - hull.getY(), macro_card::kPlainHeaderCentreY, 1);
    }
    EXPECT_GT(last, 0.99f);
    rig.editor.finishCardGlideForTest();

    rig.editor.getMacroController().setMacroCollapsed(rig.macroId, true);
    ASSERT_TRUE(fold.isLive());
    EXPECT_FALSE(fold.opennessFor(rig.macroId).has_value()) << "the fold draws a closing macro's arrow itself";
    rig.editor.finishCardGlideForTest();
}
