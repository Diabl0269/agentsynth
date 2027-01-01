// CardSegmentedSwitchTests.cpp
//
// Source/UI/Graph/CardWidgets/CardSegmentedSwitch: a choice as joined segments. One Tab stop that
// Left/Right/Home/End move; a click picks the segment under it; a right click picks nothing; a screen
// reader sees a group of titled radio buttons with the selected one checked. On a card it drives its
// choice parameter as one undo step and follows the parameter back.
//
// The label guard sweeps every switch on every module card (each tab, Sync off and on), the Depth picker and Edit
// Layout's, in every theme: each segment's label area holds its word and the word leaves ink there.
// Regression test for FRO2588: the note-division picker's 13 px segments were all padding, so S, T and D drew nothing.

#include "../../../TestWait.h"
#include "../CardBody/CardBodyTestHelpers.h"
#include "../CardBody/TabbedCardLayouts.h"
#include "../CardLayoutEditor/OnCard/OnCardTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/ADSRModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/OscillatorModule.h"
#include "SegmentLabelCheck.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/CardWidgets/NoteLengthFader.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"
#include "UI/Settings/DepthPicker.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ControlEdge.h"

using namespace cardbody_test;
using synth::ui::CardSegmentedSwitch;

namespace {

struct LoneSwitch {
    CardSegmentedSwitch control{"Waveform", {"Sine", "Square", "Saw", "Triangle"}};
    std::vector<int> picks;

    LoneSwitch() {
        control.setSize(240, 24);
        control.setSelectedIndex(1, juce::dontSendNotification);
        control.onChange = [this](int index) { picks.push_back(index); };
    }
};

} // namespace

TEST(CardSegmentedSwitch, ArrowsHomeAndEndMoveTheSelectionFromOneTabStop) {
    LoneSwitch s;
    EXPECT_TRUE(s.control.getWantsKeyboardFocus());
    for (int i = 0; i < s.control.getNumSegments(); ++i)
        EXPECT_FALSE(s.control.getSegment(i)->getWantsKeyboardFocus()) << "segments are not Tab stops";

    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 2);
    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 0);
    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 0) << "clamped at the first segment";
    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::endKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 3);
    EXPECT_FALSE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::tabKey)));
    EXPECT_EQ(s.picks, (std::vector<int>{2, 1, 0, 3})) << "one notification per change, none at the clamp";
}

TEST(CardSegmentedSwitch, AClickPicksTheSegmentUnderItAndARightClickPicksNothing) {
    LoneSwitch s;
    const auto saw = s.control.getSegment(2)->getBounds().getCentre().toFloat();
    s.control.mouseDown(mouseAt(s.control, saw, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier)));
    EXPECT_EQ(s.control.getSelectedIndex(), 1);
    s.control.mouseDown(mouseAt(s.control, saw, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
    EXPECT_EQ(s.control.getSelectedIndex(), 2);
    EXPECT_EQ(s.picks, (std::vector<int>{2}));
}

TEST(CardSegmentedSwitch, AGreyedSegmentIsSkippedByAPressAndByTheKeys) {
    LoneSwitch s;
    s.control.setSegmentEnabled(2, false);
    EXPECT_FALSE(s.control.isSegmentEnabled(2));
    const auto saw = s.control.getSegment(2)->getBounds().getCentre().toFloat();
    s.control.mouseDown(mouseAt(s.control, saw, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
    EXPECT_EQ(s.control.getSelectedIndex(), 1);
    // A screen reader's press: the greyed one is pressed first, so it has been handled once the live one has.
    for (const int i : {2, 3}) {
        auto handler = static_cast<juce::Component*>(s.control.getSegment(i))->createAccessibilityHandler();
        handler->getActions().invoke(juce::AccessibilityActionType::press);
    }
    ASSERT_TRUE(synth::test::waitUntil([&] { return !s.picks.empty(); }, 1000, 10));
    EXPECT_EQ(s.picks, (std::vector<int>{3}));
    s.control.setSelectedIndex(1, juce::dontSendNotification);
    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 3) << "Right steps over the greyed one";
    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 1);
    s.control.setSegmentEnabled(3, false);
    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::endKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 1) << "End stops at the last live segment";
    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::homeKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 0);
    s.control.setSelectedIndex(2, juce::dontSendNotification);
    EXPECT_EQ(s.control.getSelectedIndex(), 2) << "code still selects a greyed one";

    s.control.setArrowsSelect(false); // Return steps round the live segments
    s.control.setSelectedIndex(1, juce::dontSendNotification);
    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 0) << "2 and 3 are greyed, so it wraps";
}

TEST(CardSegmentedSwitch, ScreenReaderSeesAGroupOfTitledRadioButtons) {
    LoneSwitch s;
    // Built directly: getAccessibilityHandler() needs a native window, which a headless test has not.
    auto handler = s.control.createAccessibilityHandler();
    ASSERT_NE(handler, nullptr);
    EXPECT_EQ(handler->getRole(), juce::AccessibilityRole::group);
    EXPECT_EQ(handler->getTitle(), "Waveform");
    const juce::StringArray values{"Sine", "Square", "Saw", "Triangle"};
    for (int i = 0; i < s.control.getNumSegments(); ++i) {
        auto segment = static_cast<juce::Component*>(s.control.getSegment(i))->createAccessibilityHandler();
        ASSERT_NE(segment, nullptr);
        EXPECT_EQ(segment->getRole(), juce::AccessibilityRole::radioButton);
        EXPECT_EQ(segment->getTitle(), values[i]);
        EXPECT_EQ(segment->getCurrentState().isChecked(), i == 1);
        EXPECT_TRUE(s.control.getSegment(i)->getTooltip().contains(values[i]));
    }

    // An accessibility press on a segment selects it.
    auto press = static_cast<juce::Component*>(s.control.getSegment(3))->createAccessibilityHandler();
    ASSERT_TRUE(press->getActions().invoke(juce::AccessibilityActionType::press));
    synth::test::waitUntil([&] { return (s.control.getSelectedIndex()) == (3); });
    EXPECT_EQ(s.control.getSelectedIndex(), 3);
}

TEST(CardSegmentedSwitch, OnACardItDrivesItsChoiceAsOneUndoStepAndFollowsItBack) {
    CardCanvas canvas;
    auto osc = std::make_unique<OscillatorModule>();
    const auto layout = automaticLayoutWith(*osc, {{"waveform", synth::CardWidget::Segmented}});
    const auto id = canvas.add(std::move(osc), 0, 0, layout);
    canvas.editor.updateComponents();
    auto* card = canvas.card(id);
    auto* control = dynamic_cast<CardSegmentedSwitch*>(card->getCardBody()->findWidget("waveform"));
    ASSERT_NE(control, nullptr);
    auto* waveform = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(canvas.processor(id), "waveform"));
    ASSERT_NE(waveform, nullptr);
    EXPECT_EQ(control->getSelectedIndex(), waveform->getIndex());
    EXPECT_EQ(card->findMidiLearnableParamForTest(control), waveform);
    EXPECT_EQ(control->getHeight(), synth::cardbody::kRowHeight);

    const int start = waveform->getIndex();
    const int height = card->getHeight();
    ASSERT_TRUE(control->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(waveform->getIndex(), start + 1);
    EXPECT_EQ(card->getHeight(), height) << "a value change never resizes the card";

    ASSERT_TRUE(canvas.undo.undo());
    auto* restored = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(canvas.processor(id), "waveform"));
    EXPECT_EQ(restored->getIndex(), start) << "one undo step";

    restored->setValueNotifyingHost(restored->convertTo0to1(3.0f));
    auto* current = dynamic_cast<CardSegmentedSwitch*>(canvas.card(id)->getCardBody()->findWidget("waveform"));
    EXPECT_EQ(current->getSelectedIndex(), 3) << "the switch follows the parameter";

    const auto menu = rightClickOnCard(*canvas.card(id), *current);
    EXPECT_NE(menuItem(menu, "Hide from card"), nullptr);
    EXPECT_EQ(menuItem(menu, "Show as fader"), nullptr) << "a choice has no fader";
    EXPECT_EQ(current->getSelectedIndex(), 3) << "a right click picks nothing";
}

// Declared here, not included: BuiltInThemes.h is at the header-reach cap and one more includer pushes it over.
namespace synth::theme {
std::vector<Theme> builtInThemes();
}

namespace {

bool isAccentPixel(juce::Colour pixel, juce::Colour accent) {
    return pixel.getAlpha() > 200 && std::abs(pixel.getFloatRed() - accent.getFloatRed()) < 0.12f &&
           std::abs(pixel.getFloatGreen() - accent.getFloatGreen()) < 0.12f &&
           std::abs(pixel.getFloatBlue() - accent.getFloatBlue()) < 0.12f;
}

// Whether every ring pixel (the accent) lies inside the strip's border: within the outline `inset` px in, with the
// pill radius less that inset. `ringAtCorner` reports whether any ring pixel is in the top-left corner, i.e. the ring
// curves with the border instead of being cut off.
bool ringStaysInside(const juce::Image& image, juce::Colour accent, float inset, float radius, bool& ringAtCorner) {
    juce::Path inside;
    inside.addRoundedRectangle(image.getBounds().toFloat().reduced(inset), juce::jmax(0.0f, radius - inset));
    ringAtCorner = false;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x) {
            if (!isAccentPixel(image.getPixelAt(x, y), accent))
                continue;
            if (x < 6 && y < 6)
                ringAtCorner = true;
            if (!inside.contains((float)x + 0.5f, (float)y + 0.5f, 0.3f))
                return false;
        }
    return true;
}

} // namespace

// Regression test for FRO2220: the focus ring was a fixed radius 4 box while the lit tab took the look-and-feel radius,
// so the band between them was wider at the corner than along the edge. Regression test for FRO2528: the ring now
// stands inside the strip's own border, the same distance in from it at the corner as along the edge.
TEST(CardSegmentedSwitch, TheFocusRingStandsInsideTheStripBorderInEveryTheme) {
    synth::ui::setFocusRingsShownForTest(true);
    for (const auto& theme : synth::theme::builtInThemes()) {
        SCOPED_TRACE(theme.name.toStdString());
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        LoneSwitch s;
        s.control.setLookAndFeel(&lookAndFeel);
        s.control.setSize(240, 32);
        s.control.setSelectedIndex(0, juce::dontSendNotification);
        juce::Image image(juce::Image::ARGB, 240, 32, true, juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            s.control.paintEntireComponent(g, false);
        }
        bool ringAtCorner = false;
        EXPECT_TRUE(ringStaysInside(image, theme.colors.accent, theme.metrics.borderWidth, theme.metrics.pillRadius,
                                    ringAtCorner))
            << "no ring pixel is on or outside the 1 px border";
        EXPECT_TRUE(ringAtCorner) << "the ring turns the corner with the border";
        EXPECT_FALSE(isAccentPixel(image.getPixelAt(0, 16), theme.colors.accent)) << "the border column is not accent";
        s.control.setLookAndFeel(nullptr);
    }
    synth::ui::setFocusRingsShownForTest(false);
}

// The strip is one bordered control: a border all round, a hairline between neighbours and none before the first.
TEST(CardSegmentedSwitch, TheStripIsOneBorderedControlWithHairlineDividersInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        SCOPED_TRACE(theme.name.toStdString());
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        LoneSwitch s;
        s.control.setLookAndFeel(&lookAndFeel);
        s.control.setSize(240, 32);
        s.control.setSelectedIndex(3, juce::dontSendNotification);
        juce::Image image(juce::Image::ARGB, 240, 32, true, juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            s.control.paintEntireComponent(g, false);
        }
        const auto border = synth::theme::controlEdge(theme.colors, theme.colors.surface);
        const auto near = [&](juce::Point<int> p) {
            const auto c = image.getPixelAt(p.x, p.y);
            return std::abs(c.getFloatRed() - border.getFloatRed()) < 0.1f &&
                   std::abs(c.getFloatGreen() - border.getFloatGreen()) < 0.1f &&
                   std::abs(c.getFloatBlue() - border.getFloatBlue()) < 0.1f;
        };
        EXPECT_TRUE(near({120, 0})) << "top border";
        EXPECT_TRUE(near({120, 31})) << "bottom border";
        EXPECT_TRUE(near({0, 16})) << "left border";
        EXPECT_TRUE(near({239, 16})) << "right border";
        for (int i = 1; i < 4; ++i)
            EXPECT_TRUE(near({s.control.getSegment(i)->getX(), 16})) << "divider before segment " << i;
        EXPECT_FALSE(near({s.control.getSegment(0)->getX() + 1, 16})) << "no divider before the first";
        s.control.setLookAndFeel(nullptr);
    }
}

// A switch that changes the view leaves the arrows to its bar; Return picks the next segment.
TEST(CardSegmentedSwitch, ArrowsOffLeavesArrowsAndHomeEndUnusedAndReturnCyclesTheSelection) {
    LoneSwitch s;
    s.control.setArrowsSelect(false);
    for (const auto code : {juce::KeyPress::rightKey, juce::KeyPress::leftKey, juce::KeyPress::upKey,
                            juce::KeyPress::downKey, juce::KeyPress::homeKey, juce::KeyPress::endKey})
        EXPECT_FALSE(s.control.keyPressed(juce::KeyPress(code)));
    EXPECT_EQ(s.control.getSelectedIndex(), 1);
    EXPECT_TRUE(s.picks.empty());

    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 2);
    EXPECT_FALSE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))) << "Space is the transport's";
    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 3);
    EXPECT_TRUE(s.control.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(s.control.getSelectedIndex(), 0) << "the last segment wraps to the first";
    EXPECT_EQ(s.picks, (std::vector<int>{2, 3, 0}));
}

using oncard_test::OnCardRig;

namespace {

void setSync(juce::AudioProcessor& processor, bool on) {
    for (auto* p : processor.getParameters())
        if (auto* toggle = dynamic_cast<juce::AudioParameterBool*>(p))
            if (toggle->paramID.containsIgnoreCase("sync"))
                toggle->setValueNotifyingHost(on ? 1.0f : 0.0f);
}

struct Seen {
    int switches = 0, pickers = 0, tabStrips = 0;
};

void checkCard(ModuleComponent& card, Seen& seen) {
    for (auto* strip : segment_label::switchesUnder(card)) {
        ++seen.switches;
        seen.pickers += strip->getTitle().endsWith(" feel") ? 1 : 0;
        seen.tabStrips += strip->getComponentID() == "cardTabStrip" ? 1 : 0;
        segment_label::expectLabels(*strip);
    }
}

} // namespace

TEST(CardSegmentedSwitchLabels, EverySwitchOnEveryModuleCardShowsItsWordsInEveryTheme) {
    synth::ui::setReducedMotionForTest(true);
    ModuleLibraryComponent library;
    auto types = library.getDraggableModuleNames();
    for (const char* extra : {"Track In", "Rec Tap", "Track Audio", "Channel Strip", "Master", "Amp Env", "Filter Env"})
        types.addIfNotAlreadyThere(extra);

    // Every module's own card, then the tabbed layouts a saved card may still carry (no default uses tabs).
    std::vector<std::pair<juce::String, std::optional<synth::CardLayout>>> cards;
    for (const auto& type : types)
        cards.emplace_back(type, std::nullopt);
    for (const char* type : {"Pluck", "Mallet", "Wavetable"})
        cards.emplace_back(type, cardbody_test::tabbedLayout(type));

    for (const auto& theme : synth::theme::builtInThemes()) {
        SCOPED_TRACE(theme.name.toStdString());
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        Seen seen;
        for (const auto& [type, layout] : cards) {
            SCOPED_TRACE(type.toStdString());
            auto processor = synth::AIStateMapper::createModule(type);
            if (dynamic_cast<ModuleBase*>(processor.get()) == nullptr)
                continue;
            cardbody_test::CardCanvas canvas;
            canvas.editor.setLookAndFeel(&lookAndFeel);
            const auto id = canvas.add(std::move(processor), 100, 100, layout);
            canvas.editor.updateComponents();
            for (const bool sync : {false, true}) {
                SCOPED_TRACE(sync ? "Sync on" : "Sync off");
                setSync(*canvas.processor(id), sync);
                auto* card = canvas.card(id);
                ASSERT_NE(card, nullptr);
                auto* body = card->getCardBody();
                if (body != nullptr)
                    body->flushPendingConditionUpdate();
                const int tabs = body != nullptr && body->getTabStrip(0) != nullptr
                                     ? dynamic_cast<CardSegmentedSwitch*>(body->getTabStrip(0))->getNumSegments()
                                     : 1;
                for (int tab = 0; tab < tabs; ++tab) {
                    if (tabs > 1)
                        body->selectTab(0, tab);
                    checkCard(*card, seen);
                }
            }
            canvas.editor.setLookAndFeel(nullptr);
        }
        EXPECT_GE(seen.pickers, 4) << "the ADSR's four division pickers were swept";
        EXPECT_GE(seen.tabStrips, 1);
        EXPECT_GT(seen.switches, seen.pickers + seen.tabStrips);
    }
    synth::ui::setReducedMotionForTest(std::nullopt);
}

TEST(CardSegmentedSwitchLabels, DepthPickerAndEditLayoutSwitchesShowTheirWordsInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        SCOPED_TRACE(theme.name.toStdString());
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);

        synth::ui::DepthPicker depth;
        depth.setLookAndFeel(&lookAndFeel);
        depth.setBounds(0, 0, 320, synth::ui::DepthPicker::kPreferredHeight);
        segment_label::expectLabels(depth.getSwitchForTest());
        depth.setLookAndFeel(nullptr);

        OnCardRig rig;
        const auto id = rig.add(std::make_unique<ADSRModule>());
        auto* editor = rig.openOnCard(id);
        ASSERT_NE(editor, nullptr);
        editor->setLookAndFeel(&lookAndFeel);
        segment_label::expectLabels(editor->getTimeTempoSwitchForTest());
        int panelSwitches = 0;
        for (const auto* key : {"attack", "sustain"}) {
            auto* outline = editor->getOutlineForTest(key);
            ASSERT_NE(outline, nullptr) << key;
            rig.panelLaunched.reset();
            outline->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
            ASSERT_NE(rig.panelLaunched, nullptr);
            rig.panelLaunched->setLookAndFeel(&lookAndFeel);
            for (auto* strip : segment_label::switchesUnder(*rig.panelLaunched)) {
                ++panelSwitches;
                segment_label::expectLabels(*strip);
            }
            rig.panelLaunched->setLookAndFeel(nullptr);
        }
        EXPECT_GE(panelSwitches, 2) << "the control panel's pair switches were swept";
        editor->setLookAndFeel(nullptr);
    }
}

// A strip with room keeps the tab look: 12 px each side of a label, centred whatever room a parked dot would need.
TEST(CardSegmentedSwitchLabels, AWideStripKeepsItsPaddingAndATightOneGivesItToTheWords) {
    const auto areaOf = [](CardSegmentedSwitch& s) {
        return synth::theme::AppLookAndFeel::textButtonLabelArea(*dynamic_cast<juce::TextButton*>(s.getSegment(0)));
    };
    CardSegmentedSwitch wide("Waveform", {"Sine", "Saw"});
    wide.setSize(200, 24);
    EXPECT_EQ(areaOf(wide), juce::Rectangle<int>(12, 0, 76, 24));
    wide.setLabelClearRight(23);
    EXPECT_EQ(areaOf(wide), juce::Rectangle<int>(12, 0, 76, 24)) << "no dot parked: the room is not reserved";
    wide.setSegmentDotParked(0, true);
    EXPECT_EQ(areaOf(wide), juce::Rectangle<int>(12, 0, 76, 24)) << "a segment wide enough keeps its word centred";

    CardSegmentedSwitch tight("Feel", {"S", "T", "D"});
    tight.setSize(40, 24);
    EXPECT_GE(areaOf(tight).getWidth(), synth::theme::AppLookAndFeel::uiTextWidth("S", 13.0f));
    EXPECT_LE(areaOf(tight).getRight(), tight.getSegment(0)->getWidth()) << "inside its own segment";
    tight.setSize(200, 24);
    EXPECT_EQ(areaOf(tight).getX(), 12) << "the padding comes back with the room";
}

// Regression test for FRO2588: Tab skipped the S | T | D picker, taking the fader around it as one stop.
TEST(CardSegmentedSwitch, TabReachesEveryNoteDivisionPickerRightAfterItsFader) {
    synth::ui::setReducedMotionForTest(true);
    cardbody_test::CardCanvas canvas;
    const auto id = canvas.add(std::make_unique<ADSRModule>(), 100, 100);
    canvas.editor.updateComponents();
    setSync(*canvas.processor(id), true);
    auto* card = canvas.card(id);
    card->getCardBody()->flushPendingConditionUpdate();
    const auto stops = card->getKeyboardControls();
    for (const auto* paramId : {"attackDiv", "holdDiv", "decayDiv", "releaseDiv"}) {
        auto* fader = dynamic_cast<synth::ui::NoteLengthFader*>(card->getCardBody()->findWidget(paramId));
        ASSERT_NE(fader, nullptr) << paramId;
        const auto at = std::find(stops.begin(), stops.end(), fader);
        ASSERT_NE(at, stops.end()) << paramId;
        ASSERT_NE(at + 1, stops.end()) << paramId;
        EXPECT_EQ(*(at + 1), &fader->getPicker()) << paramId;
    }
    synth::ui::setReducedMotionForTest(std::nullopt);
}

// Regression test for FRO2588: the fader rang its cap while the keys were on the picker inside it, a second ring. Each
// picker is also named after its stage, so a screen reader can tell them apart.
TEST(CardSegmentedSwitch, AFocusedNoteDivisionPickerIsNamedAndRingsAloneWithoutItsFader) {
    synth::ui::setReducedMotionForTest(true);
    synth::theme::AppLookAndFeel lookAndFeel;
    lookAndFeel.applyTheme(synth::theme::builtInThemes().front());
    cardbody_test::CardCanvas canvas;
    canvas.editor.setLookAndFeel(&lookAndFeel);
    const auto id = canvas.add(std::make_unique<ADSRModule>(), 100, 100);
    canvas.editor.updateComponents();
    setSync(*canvas.processor(id), true);
    auto* card = canvas.card(id);
    card->getCardBody()->flushPendingConditionUpdate();
    synth::ui::NoteLengthFader* fader = nullptr;
    for (const auto& [paramId, name] : {std::pair{"holdDiv", "Hold feel"}, std::pair{"attackDiv", "Attack feel"}}) {
        fader = dynamic_cast<synth::ui::NoteLengthFader*>(card->getCardBody()->findWidget(paramId));
        ASSERT_NE(fader, nullptr);
        EXPECT_EQ(fader->getPicker().getTitle(), name);
    }

    const auto travel = [&] {
        const auto whole = segment_label::paintOf(*fader);
        return whole.getClippedImage(whole.getBounds().withTrimmedBottom(synth::ui::NoteLengthFader::kPickerHeight));
    };
    const auto same = [](const juce::Image& a, const juce::Image& b) {
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
                if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                    return false;
        return true;
    };
    const auto rest = travel();
    canvas.editor.addToDesktop(0);
    canvas.editor.setVisible(true);
    fader->grabKeyboardFocus();
    if (!synth::test::waitUntil([&] { return fader->hasKeyboardFocus(false); }, 1000, 20))
        GTEST_SKIP() << "this platform gives the test window no keyboard focus";
    EXPECT_FALSE(same(travel(), rest)) << "the fader itself still rings its cap";
    fader->getPicker().grabKeyboardFocus();
    ASSERT_TRUE(synth::test::waitUntil([&] { return fader->getPicker().hasKeyboardFocus(false); }, 1000, 20));
    EXPECT_TRUE(same(travel(), rest)) << "no ring on the cap while the picker has the keys";
    canvas.editor.removeFromDesktop();
    canvas.editor.setLookAndFeel(nullptr);
    synth::ui::setReducedMotionForTest(std::nullopt);
}

// Regression test for FRO2826: room reserved for an occasional parked dot pushed every tab title off centre, dot or no
// dot. A title rests centred; only a tab too narrow to keep it clear of a dot moves it, and only while the dot is
// there.
TEST(CardSegmentedSwitchLabels, ATitleRestsCentredAndMovesAsideOnlyWhileADotIsParkedOnATightTab) {
    synth::ui::setReducedMotionForTest(true);
    const int clear = 23;
    CardSegmentedSwitch strip("Control tabs", {"String", "Pick", "Tune"});
    strip.setSize(180, 24); // 60 px tabs: String's centred word is 14 px in, short of the dot's 23
    strip.setLabelClearRight(clear);
    const auto centreOffset = [&](int i) {
        auto* segment = dynamic_cast<juce::TextButton*>(strip.getSegment(i));
        const auto area = synth::theme::AppLookAndFeel::textButtonLabelArea(*segment);
        return area.getCentreX() - segment->getWidth() * 0.5f;
    };
    const auto roomRight = [&](int i) { // from the word's right edge to the tab's
        auto* segment = dynamic_cast<juce::TextButton*>(strip.getSegment(i));
        const auto area = synth::theme::AppLookAndFeel::textButtonLabelArea(*segment);
        const float word = (float)synth::theme::AppLookAndFeel::uiTextWidth(segment->getButtonText(), 13.0f);
        return segment->getWidth() - (area.getX() + (area.getWidth() + word) * 0.5f);
    };
    for (int i = 0; i < 3; ++i)
        EXPECT_LE(std::abs(centreOffset(i)), 1.0f) << "no dot: segment " << i << " is centred";

    strip.setSegmentDotParked(0, true);
    EXPECT_GE(roomRight(0), (float)clear - 1.0f) << "the word on the dot's tab stands clear of the dot";
    EXPECT_LE(std::abs(centreOffset(1)), 1.0f) << "the other tabs stay centred";
    EXPECT_LE(std::abs(centreOffset(2)), 1.0f);

    strip.setSegmentDotParked(0, false);
    EXPECT_LE(std::abs(centreOffset(0)), 1.0f) << "and it comes back when the dot goes";
    synth::ui::setReducedMotionForTest(std::nullopt);
}

// Motion: the title glides aside for a parked dot and back when it goes; it never jumps, and an in-between
// frame exists (the shift is strictly between 0 and 1 mid-glide, and the word's left edge follows it).
TEST(CardSegmentedSwitchLabels, ATitleGlidesAsideForADotAndBackWithNoJump) {
    synth::ui::setReducedMotionForTest(false);
    CardSegmentedSwitch strip("Control tabs", {"String", "Pick", "Tune"});
    strip.setSize(180, 24); // 60 px tabs: String's centred word is 14 px in, short of the dot's 23
    strip.setLabelClearRight(23);
    strip.setDotGlideOffScreenForTest(true);
    const auto roomRight = [&] { // from the word's right edge to the tab's
        auto* segment = dynamic_cast<juce::TextButton*>(strip.getSegment(0));
        const auto area = synth::theme::AppLookAndFeel::textButtonLabelArea(*segment);
        const float word = (float)synth::theme::AppLookAndFeel::uiTextWidth(segment->getButtonText(), 13.0f);
        return segment->getWidth() - (area.getX() + (area.getWidth() + word) * 0.5f);
    };
    const float centred = roomRight();
    strip.setSegmentDotParked(0, true);
    EXPECT_EQ(roomRight(), centred) << "the glide starts from where the word is: no jump on the first frame";
    strip.stepDotGlideForTest(0.0);
    strip.stepDotGlideForTest(60.0);
    const float mid = roomRight();
    EXPECT_GT(mid, centred) << "an in-between frame: the word is on its way";
    EXPECT_GT(strip.getSegmentDotShift(0), 0.0f);
    EXPECT_LT(strip.getSegmentDotShift(0), 1.0f);
    strip.completeDotGlideForTest();
    const float aside = roomRight();
    EXPECT_GT(aside, mid);
    EXPECT_GE(aside, 22.0f) << "it lands clear of the dot";

    strip.setSegmentDotParked(0, false);
    EXPECT_EQ(roomRight(), aside) << "and leaves from where it stands";
    strip.stepDotGlideForTest(0.0);
    strip.stepDotGlideForTest(60.0);
    EXPECT_LT(roomRight(), aside);
    EXPECT_GT(roomRight(), centred);
    strip.completeDotGlideForTest();
    EXPECT_LE(std::abs(roomRight() - centred), 0.5f) << "back in the middle";
    synth::ui::setReducedMotionForTest(std::nullopt);
}
