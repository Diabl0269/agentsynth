// MacroFaceHeaderTests.cpp
//
// The look of a folded custom module's title strip (Source/MacroFaceHeader.h): an icon, the title's size and what
// stands between the port names, saved with the face, chosen in Edit Layout's Header panel and undone one pick at a
// time. docs/macros/custom-module-design.md#the-header.

#include "MacroFaceRig.h"
#include "SnippetManager.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutHeaderPanel.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Macros/MacroCardComponent/MacroCardHeader.h"
#include "UI/Macros/MacroCardComponent/MacroFaceGeometry.h"
#include "UI/Macros/MacroCardComponent/MacroFaceMeasure.h"

using namespace macro_face_test;
using synth::MacroFaceHeader;
using Icon = MacroFaceHeader::Icon;
using Title = MacroFaceHeader::Title;
using Between = MacroFaceHeader::Between;

namespace {

void setHeader(FaceRig& rig, const MacroFaceHeader& header) {
    auto face = *rig.macro().shownFace();
    face.header = header;
    rig.editor.getMacroController().setMacroFace(rig.macroId, face);
}

/** Wobble Bass with its suggested face saved: its own Macros knobs lead it. */
struct KnobRig : FaceRig {
    KnobRig()
        : FaceRig(kWobbleBass) {
        if (auto* editing = open())
            editing->done();
    }
};

/** The jacks as the port layout gives them, each checked against the end its cable is drawn to. */
void expectJacksOnTheirCables(FaceRig& rig, int strip) {
    auto& controller = rig.editor.getMacroController();
    const auto ports = controller.macroCardPortLayout(rig.macroId);
    ASSERT_FALSE(ports.empty());
    for (const auto& port : ports) {
        EXPECT_EQ(port.jackPos.y, strip + macro_face::kFirstJack + port.row * macro_face::kRowStep);
        const auto anchor = controller.collapsedCardJackAnchor(controller.resolveMemberNodeId(port.nodeUuid),
                                                               std::max(0, port.visibleJack), port.isInput);
        ASSERT_TRUE(anchor.has_value());
        EXPECT_EQ(anchor->toInt(), rig.card()->getPosition() + port.jackPos);
    }
}

int heightOfASnippetOf(FaceRig& rig) {
    rig.editor.getMacroController().selectMacro(rig.macroId, false);
    return macro_face::estimateSnippetCardSize(rig.editor.extractSelectionSnippet("Copy")).y;
}

/** The knobs drawn between the port names. */
std::vector<const synth::CardBodyItem*> bandOf(FaceRig& rig) {
    std::vector<const synth::CardBodyItem*> out;
    for (const auto& item : rig.card()->getCardBody()->getPlan().items)
        if (item.inBand)
            out.push_back(&item);
    return out;
}

synth::ui::CardLayoutHeaderPanel* openHeader(FaceRig& rig) {
    auto* editing = rig.onCard() != nullptr ? rig.onCard() : rig.open();
    if (editing == nullptr || !editing->getEditBarForTest().getHeaderButton().onClick)
        return nullptr;
    editing->getEditBarForTest().getHeaderButton().onClick();
    return editing->getHeaderPanelForTest();
}

bool right(juce::Component& row) { return row.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)); }

} // namespace

TEST(MacroFaceHeader, EveryChoiceComesBackFromAProjectAndAnUnknownWordIsTheDefault) {
    for (const auto icon : {Icon::None, Icon::Wave, Icon::Bolt, Icon::Star})
        for (const auto title : {Title::Small, Title::Normal, Title::Large})
            for (const auto between : {Between::Empty, Between::Knobs, Between::Wave}) {
                synth::MacroFace face;
                face.header = {icon, title, between};
                const auto back = synth::MacroFace::fromVar(face.toVar());
                ASSERT_TRUE(back.has_value());
                EXPECT_EQ(back->header, face.header);
            }
    EXPECT_FALSE(synth::MacroFace().toVar().hasProperty("header")) << "a plain header is not written";
    auto odd = synth::MacroFace().toVar();
    odd.getDynamicObject()->setProperty("header", juce::JSON::parse(R"({"icon":"cat","title":7,"between":"wave"})"));
    const auto read = synth::MacroFace::fromVar(odd);
    ASSERT_TRUE(read.has_value()) << "a header never costs a macro its face";
    EXPECT_EQ(read->header, (MacroFaceHeader{Icon::None, Title::Normal, Between::Wave}));
}

TEST(MacroFaceHeader, AProjectFromBeforeOpensWithThePlainHeader) {
    FaceRig rig(true);
    EXPECT_EQ(rig.macro().face->header, MacroFaceHeader());
    EXPECT_EQ(rig.card()->titleStrip(), macro_face::kTitleStrip);
    EXPECT_EQ(rig.card()->betweenHeight(), 0);
}

TEST(MacroFaceHeader, ThePortsFollowEveryTitleSizeAndNothingElseMovesThem) {
    FaceRig rig(true);
    int last = 0;
    for (const auto title : {Title::Small, Title::Normal, Title::Large}) {
        const int strip = macro_face::titleStripFor(title);
        EXPECT_GT(strip, last);
        last = strip;
        for (const auto icon : {Icon::None, Icon::Star}) {
            setHeader(rig, {icon, title, Between::Empty});
            EXPECT_EQ(rig.card()->titleStrip(), strip);
            expectJacksOnTheirCables(rig, strip);
            EXPECT_EQ(rig.card()->getFoldButton()->getBounds().getCentreY(), strip / 2);
            EXPECT_EQ(rig.card()->getHeight(), heightOfASnippetOf(rig)) << "the drop outline is the card that lands";
        }
    }
}

TEST(MacroFaceHeader, TheIconStandsBeforeTheNameAndTakesItsRoom) {
    juce::SoftwareImageType software;
    for (const auto icon : {Icon::Wave, Icon::Bolt, Icon::Star}) {
        juce::Image image(juce::Image::ARGB, 40, 40, true, software);
        {
            juce::Graphics g(image);
            macro_card::paintTitleIcon(g, icon, {10.0f, 10.0f, 14.0f, 14.0f}, juce::Colours::white);
        }
        int inked = 0, outside = 0;
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < 40; ++x)
                if (image.getPixelAt(x, y).getAlpha() > 40)
                    ++(juce::Rectangle<int>(9, 9, 16, 16).contains(x, y) ? inked : outside);
        EXPECT_GT(inked, 12) << (int)icon;
        EXPECT_EQ(outside, 0) << (int)icon;
    }
}

TEST(MacroFaceHeader, TheMacrosOwnKnobsStandBetweenThePortNamesAndLeaveTheBody) {
    for (const double width : synth::MacroFace::kWidthSteps) {
        SCOPED_TRACE(width);
        KnobRig rig;
        ASSERT_TRUE(rig.hasFace());
        auto face = *rig.macro().face;
        face.widthStep = width;
        face.header.between = Between::Knobs;
        rig.editor.getMacroController().setMacroFace(rig.macroId, face);
        auto* card = rig.card();
        const auto band = bandOf(rig);
        ASSERT_FALSE(band.empty());
        EXPECT_LE((int)band.size(), macro_face::knobsBetween(width));
        const int top = macro_face::bodyTop(1, card->titleStrip(), card->betweenHeight());
        std::vector<juce::Rectangle<int>> taken;
        for (const auto* item : band) {
            EXPECT_GE(synth::macroIndexOf(item->param->paramID), 0);
            ASSERT_NE(item->widget, nullptr);
            EXPECT_TRUE(item->widget->isVisible());
            const auto box = item->label != nullptr ? item->widget->getBounds().getUnion(item->label->getBounds())
                                                    : item->widget->getBounds();
            EXPECT_GE(box.getY(), card->titleStrip());
            EXPECT_LE(box.getBottom(), top);
            for (const auto& port : rig.editor.getMacroController().macroCardPortLayout(rig.macroId))
                EXPECT_FALSE(box.intersects(port.labelArea)) << port.name;
            for (const auto& other : taken)
                EXPECT_FALSE(box.intersects(other));
            taken.push_back(box);
        }
        for (const auto& item : card->getCardBody()->getPlan().items)
            if (!item.inBand && item.widget != nullptr && item.widget->isVisible())
                EXPECT_GE(item.widget->getY(), top) << item.captionText();
        EXPECT_EQ(card->getHeight(), heightOfASnippetOf(rig));
        expectJacksOnTheirCables(rig, card->titleStrip());
    }
}

TEST(MacroFaceHeader, KnobsAskedForOnAFaceWithNoneLeaveNoRoom) {
    FaceRig rig(true);
    const int plain = rig.card()->getHeight();
    setHeader(rig, {Icon::None, Title::Normal, Between::Knobs});
    EXPECT_EQ(rig.card()->betweenHeight(), 0);
    EXPECT_EQ(rig.card()->getHeight(), plain);
}

TEST(MacroFaceHeader, TheLiveWaveNeedsAnAudioOutputAndGoesWithIt) {
    FaceRig rig(true);
    const int plain = rig.card()->getHeight();
    setHeader(rig, {Icon::None, Title::Normal, Between::Wave});
    auto* card = rig.card();
    ASSERT_NE(card->getLiveWave(), nullptr);
    EXPECT_TRUE(card->getLiveWave()->isVisible());
    EXPECT_EQ(card->getLiveWave()->getHeight(), macro_face::kWaveHeight);
    EXPECT_GT(card->getHeight(), plain);
    EXPECT_EQ(card->getHeight(), heightOfASnippetOf(rig));
    EXPECT_FALSE(card->hitTest(-1, -1));
    EXPECT_EQ(card->getComponentAt(card->getLiveWave()->getBounds().getCentre()), card)
        << "a press on the picture is the card's";
    for (const auto& port : rig.editor.getMacroController().macroCardPortLayout(rig.macroId))
        EXPECT_FALSE(card->getLiveWave()->getBounds().intersects(port.labelArea));

    rig.editor.getMacroController().deleteBottomMacroPort(rig.macroId, false);
    EXPECT_EQ(rig.card()->betweenHeight(), 0) << "no output, no room kept for its picture";
}

TEST(MacroFaceHeader, ALayoutEditKeepsTheHeader) {
    KnobRig rig;
    const MacroFaceHeader look{Icon::Bolt, Title::Large, Between::Wave};
    setHeader(rig, look);
    auto* editing = rig.open();
    ASSERT_NE(editing, nullptr);
    ASSERT_TRUE(rig.remove(rig.drawn()[rig.drawn().size() - 1]));
    EXPECT_EQ(rig.macro().face->header, look);
    ASSERT_TRUE(editing->getEditBarForTest().getArrangeSwitch().keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_EQ(rig.macro().face->header, look);
}

TEST(MacroFaceHeader, EachPickInThePanelIsOneUndoStepAndCancelGivesTheOpeningLookBack) {
    FaceRig rig(true);
    const auto opening = *rig.macro().face;
    const auto colour = rig.macro().colour;
    auto* panel = openHeader(rig);
    ASSERT_NE(panel, nullptr);
    int serial = rig.undo.getEditSerial();
    ASSERT_TRUE(right(panel->getIconSwitch()));
    EXPECT_EQ(rig.macro().face->header.icon, Icon::Wave);
    EXPECT_EQ(rig.undo.getEditSerial(), ++serial);
    ASSERT_TRUE(right(panel->getTitleSwitch()));
    EXPECT_EQ(rig.macro().face->header.title, Title::Large);
    EXPECT_EQ(rig.undo.getEditSerial(), ++serial);
    EXPECT_EQ(rig.onCard()->getHeaderPanelForTest(), panel) << "the panel stays open over a pick";

    ASSERT_TRUE(rig.undoOnce());
    EXPECT_EQ(rig.macro().face->header, (MacroFaceHeader{Icon::Wave, Title::Normal, Between::Empty}));
    EXPECT_EQ(panel->getTitleSwitch().getSelectedIndex(), (int)Title::Normal) << "the panel shows what came back";

    rig.editor.getMacroController().setMacroColour(rig.macroId, juce::Colour(0xff00aa44));
    rig.onCard()->cancel();
    EXPECT_EQ(*rig.macro().face, opening);
    EXPECT_EQ(rig.macro().colour, colour);
}

TEST(MacroFaceHeader, ThePanelGreysWhatHasNothingToShowAndSaysWhy) {
    FaceRig rig(true); // no knob of its own
    auto* panel = openHeader(rig);
    ASSERT_NE(panel, nullptr);
    EXPECT_FALSE(panel->getBetweenSwitch().isSegmentEnabled((int)Between::Knobs));
    EXPECT_TRUE(panel->getBetweenSwitch().isSegmentEnabled((int)Between::Wave));
    EXPECT_EQ(panel->getHintText(), "My knobs: add a knob of your own first");
    ASSERT_TRUE(right(panel->getBetweenSwitch())) << "keys step over the greyed one";
    EXPECT_EQ(rig.macro().face->header.between, Between::Wave);

    KnobRig own;
    panel = openHeader(own);
    ASSERT_NE(panel, nullptr);
    EXPECT_TRUE(panel->getBetweenSwitch().isSegmentEnabled((int)Between::Knobs));
    EXPECT_TRUE(panel->getHintText().isEmpty());
}

TEST(MacroFaceHeader, EscapeClosesThePanelAndLeavesTheSessionOpen) {
    FaceRig rig(true);
    auto* panel = openHeader(rig);
    ASSERT_NE(panel, nullptr);
    ASSERT_TRUE(panel->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    ASSERT_NE(rig.onCard(), nullptr);
    EXPECT_EQ(rig.onCard()->getHeaderPanelForTest(), nullptr);
    std::vector<juce::Component*> rows{&panel->getIconSwitch(), &panel->getTitleSwitch(), &panel->getBetweenSwitch(),
                                       &panel->getColourButton()};
    for (size_t i = 0; i < rows.size(); ++i) {
        EXPECT_EQ(rows[i]->getExplicitFocusOrder(), (int)i + 1);
        EXPECT_TRUE(rows[i]->getWantsKeyboardFocus());
        EXPECT_TRUE(rows[i]->getTitle().isNotEmpty());
    }
}

TEST(MacroFaceHeader, TheBarHoldsTheSwitchAndThreeButtonsOnTheNarrowestCard) {
    KnobRig rig;
    auto* editing = rig.open();
    ASSERT_NE(editing, nullptr);
    auto& bar = editing->getEditBarForTest();
    ASSERT_TRUE(bar.getArrangeSwitch().isVisible());
    std::vector<juce::Component*> parts{&bar.getArrangeSwitch(), &bar.getHeaderButton(), &bar.getCancelButton(),
                                        &bar.getDoneButton()};
    int x = 0;
    for (auto* part : parts) {
        EXPECT_GE(part->getX(), x);
        EXPECT_GE(part->getWidth(), 42);
        x = part->getRight() + 1;
    }
    EXPECT_LE(x - 1, bar.getWidth());
    EXPECT_GE(bar.getArrangeSwitch().getWidth(), 100) << "both words fit";
}

// The strip is as far along as the card's own edge, so the jacks and the header move in one glide with the card.
TEST(MacroFaceHeader, ANewTitleSizeGlidesTheStripWithTheCard) {
    FaceRig rig(kWobbleBass, {}, false);
    auto& glide = rig.editor.getCardGlideForTest();
    glide.setForceAnimateForTest(true);
    rig.open()->done();
    rig.editor.finishCardGlideForTest();
    auto* editing = rig.open();
    ASSERT_NE(editing, nullptr);
    editing->setForceAnimateForTest(true);
    editing->finishMotionForTest();
    auto* panel = openHeader(rig);
    ASSERT_NE(panel, nullptr);
    const int from = rig.card()->getHeight();
    ASSERT_TRUE(right(panel->getTitleSwitch()));
    ASSERT_TRUE(editing->isGlidingForTest());
    int last = 0;
    bool between = false;
    for (const float ms : {0.0f, 20.0f, 50.0f, 90.0f, 130.0f}) {
        editing->stepGlideForTest(ms);
        const int strip = rig.card()->titleStrip();
        EXPECT_GE(strip, last) << ms;
        if (ms == 0.0f) {
            EXPECT_EQ(rig.card()->getHeight(), from);
            EXPECT_EQ(strip, macro_face::kTitleStrip);
        }
        between = between || (strip > macro_face::kTitleStrip && strip < macro_face::kLargeTitleStrip);
        last = strip;
        expectJacksOnTheirCables(rig, strip);
    }
    EXPECT_TRUE(between);
    editing->finishMotionForTest();
    rig.editor.finishCardGlideForTest();
    EXPECT_EQ(rig.card()->titleStrip(), macro_face::kLargeTitleStrip);
    expectJacksOnTheirCables(rig, macro_face::kLargeTitleStrip);
}
