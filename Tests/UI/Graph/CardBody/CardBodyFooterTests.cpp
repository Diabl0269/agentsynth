// CardBodyFooterTests.cpp
//
// Source/UI/Graph/CardBody/CardBodyFooter.cpp: a layout's footer section (CardSection::kFooterId) is
// one compact row at the bottom of the body, above the More row. A toggle is the small pill, a level a
// horizontal fader, and the card's chrome toggles (Show Envelope Graph) join the row as pills; Show Scope
// is a chip in the card header, never in the footer. Also the size estimate against a real card for layouts
// with conditions, a footer and a More row.

#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "CardBodyTestHelpers.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/OscillatorModule.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyMeasure.h"
#include "UI/Graph/CardBody/DefaultLayouts/DefaultCardLayoutsFamilies.h"
#include "UI/Graph/CardWidgets/CardFader.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

using namespace cardbody_test;
using namespace synth::cardlayout;

namespace {

synth::CardLayout layoutOf(std::vector<synth::CardSection> sections) {
    synth::CardLayout layout;
    layout.sections = std::move(sections);
    return layout;
}

bool isPill(const juce::Component& component) {
    return (bool)component.getProperties()[synth::theme::AppLookAndFeel::kTogglePillProperty];
}

juce::ToggleButton* chromeToggle(ModuleComponent& card, const juce::String& text) {
    for (auto* child : card.getChildren())
        if (auto* toggle = dynamic_cast<juce::ToggleButton*>(child);
            toggle != nullptr && (toggle->getButtonText() == text || toggle->getTitle() == text))
            return toggle;
    return nullptr;
}

// The Oscillator with its pitch knobs in the body and Level in the footer; Poly joins the footer on its
// own, the rest folds into More. The footer is listed first to show it is drawn last regardless.
synth::CardLayout oscillatorWithFooter() {
    return layoutOf(
        {footer({param("level")}),
         section("main", std::nullopt, {param("waveform"), param("octave"), param("coarse"), param("fine")})});
}

} // namespace

// The pill width is measured in the embedded Inter, not the system typeface, so it is the same fixed
// number of pixels on macOS, Windows and Linux (it was 79 on macOS and 81 on Windows when it used the
// system font). A different value here means the text measure left the embedded font.
TEST(CardBodyFooter, ThePillWidthComesFromTheEmbeddedFontSoItIsTheSameOnEveryPlatform) {
    EXPECT_EQ(synth::theme::AppLookAndFeel::togglePillWidth("Show Scope"), 79);
}

TEST(CardBodyFooter, TheFooterRowHoldsAPillAndAFaderAndNoShowScope) {
    CardCanvas canvas;
    const auto id = canvas.add(std::make_unique<OscillatorModule>(), 0, 0, oscillatorWithFooter());
    canvas.editor.updateComponents();
    auto* card = canvas.card(id);
    auto* body = card->getCardBody();
    ASSERT_TRUE(body->hasFooter());

    auto* poly = dynamic_cast<juce::ToggleButton*>(body->findWidget("poly"));
    auto* level = dynamic_cast<synth::ui::CardFader*>(body->findWidget("level"));
    ASSERT_NE(poly, nullptr);
    ASSERT_NE(level, nullptr) << "a footer level is a horizontal fader";
    EXPECT_EQ(chromeToggle(*card, synth::ui::actiontext::kShowScope)->getParentComponent(), card)
        << "Show Scope is the header chip, a child of the card itself";
    EXPECT_LT(chromeToggle(*card, synth::ui::actiontext::kShowScope)->getY(), ModuleComponent::kHeaderHeight);
    EXPECT_FALSE(isPill(*chromeToggle(*card, synth::ui::actiontext::kShowScope)));
    EXPECT_TRUE(isPill(*poly)) << "Poly joins the footer as a pill";
    EXPECT_EQ(level->getSliderStyle(), juce::Slider::LinearHorizontal);

    // A footer row holds items on one line; the footer's gaps are wide enough for Edit Layout's outlines (kFooterGap).
    const int rowCentre = level->getBounds().getCentreY();
    EXPECT_TRUE(poly->isVisible());
    if (poly->getBounds().getCentreY() != rowCentre)
        EXPECT_EQ(poly->getBounds().getCentreY(),
                  level->getBottom() + synth::cardbody::kFooterRowGap + synth::cardbody::kFooterRowHeight / 2)
            << "a wrapped row";
    EXPECT_TRUE(card->getLocalBounds().contains(poly->getBounds()));
    EXPECT_FALSE(poly->getBounds().intersects(level->getBounds()));
    EXPECT_GT(level->getY(), body->findWidget("fine")->getBottom()) << "the footer sits under the body";
    ASSERT_TRUE(body->hasMoreRow()) << "unison, detune, pan, pulse width and glide fold into More";
    EXPECT_GE(body->getMoreButton()->getY(), level->getBottom()) << "the More row stays under the footer";

    // Keyboard, focus ring, name and tooltip are the toggle's own.
    for (auto* pill : {poly}) {
        EXPECT_TRUE(pill->getWantsKeyboardFocus());
        EXPECT_TRUE(pill->getTitle().isNotEmpty());
        EXPECT_TRUE(pill->getTooltip().isNotEmpty());
    }

    // A footer toggle still drives its parameter.
    poly->setToggleState(true, juce::sendNotificationSync);
    EXPECT_TRUE(findParameterByID(canvas.processor(id), "poly")->getValue() > 0.5f);
}

TEST(CardBodyFooter, ALongVerticalFaderInTheFooterStillBecomesAHorizontalFader) {
    OscillatorModule osc;
    const auto plan =
        synth::CardBodyPlan::forModule(osc, layoutOf({footer({param("level", synth::CardWidget::FaderVLong)}),
                                                      section("main", std::nullopt, {param("fine")})}));
    EXPECT_EQ(plan.items[(size_t)plan.findParam("level")].kind, synth::CardBodyItem::Kind::FaderH);
}

TEST(CardBodyFooter, ACardWithoutAFooterHasNoShowScopeRowAndKeepsItsPolyAsAControl) {
    CardCanvas canvas;
    const auto plain = canvas.add(std::make_unique<OscillatorModule>(), 0, 0,
                                  layoutOf({section("main", std::nullopt, {param("waveform"), param("octave")})}));
    const auto withFooter = canvas.add(std::make_unique<OscillatorModule>(), 400, 0, oscillatorWithFooter());
    canvas.editor.updateComponents();
    for (const auto id : {plain, withFooter}) {
        auto* scope = chromeToggle(*canvas.card(id), synth::ui::actiontext::kShowScope);
        ASSERT_NE(scope, nullptr);
        EXPECT_FALSE(isPill(*scope));
        EXPECT_LT(scope->getBounds().getCentreY(), ModuleComponent::kHeaderHeight)
            << "a header chip, not a row or a pill";
    }
    EXPECT_FALSE(isPill(*canvas.card(plain)->getCardBody()->findWidget("poly")));
}

TEST(CardBodyFooter, TheFilterKeepsShowResponseAndSpectrumOnItsPictureEvenWithAFooter) {
    CardCanvas canvas;
    const auto layout =
        layoutOf({section("main", std::nullopt, {param("filterType"), param("cutoff"), param("resonance")}),
                  footer({param("outputLevel")})});
    const auto id = canvas.add(std::make_unique<FilterModule>(), 0, 0, layout);
    canvas.editor.updateComponents();
    auto* card = canvas.card(id);
    auto* response = chromeToggle(*card, synth::cardbody::kShowResponseText);
    auto* spectrum = chromeToggle(*card, synth::ui::actiontext::kShowSpectrum);
    ASSERT_NE(response, nullptr);
    ASSERT_NE(spectrum, nullptr);
    EXPECT_FALSE(isPill(*response)) << "an icon on the picture, not a footer pill";
    EXPECT_FALSE(isPill(*spectrum));
    EXPECT_TRUE(spectrum->isVisible()) << "the picture is shown by default";
    auto* level = card->getCardBody()->findWidget("outputLevel");
    EXPECT_LT(spectrum->getBottom(), level->getY()) << "above the footer's row";
    EXPECT_TRUE(card->getLocalBounds().contains(spectrum->getBounds()));
    EXPECT_GE(level->getY(), card->getCardBody()->findWidget("resonance")->getBottom());
}

// The size estimate measures the code default exactly as the card draws it: a swap group, a section
// shown and one hidden by their conditions, a More row and the footer with its chrome pills.
TEST(CardBodyFooter, TheEstimateMatchesTheRealCardWithConditionsAFooterAndMore) {
    synth::CardSection freeRunning = section("free", juce::String("Free running"), {param("glide"), param("phase")});
    freeRunning.visibleWhen = synth::CardCondition{"mode", {"false"}, synth::CardConditionEffect::Show};
    synth::CardSection synced = section("synced", std::nullopt, {param("fadeIn")});
    synced.visibleWhen = synth::CardCondition{"mode", {"true"}, synth::CardConditionEffect::Show};
    const std::map<juce::String, synth::CardLayout> layouts{
        {"LFO",
         layoutOf({section("main", std::nullopt,
                           {param("shape", synth::CardWidget::Segmented), showWhen(param("rateHz"), "mode", {"false"}),
                            showWhen(param("rateSync"), "mode", {"true"}), param("level")}),
                   freeRunning, synced, footer({param("bipolar"), param("retrig")})})},
        {"Filter", layoutOf({section("main", std::nullopt, {param("cutoff"), param("resonance")}),
                             footer({param("outputLevel")})})},
        {"Oscillator", oscillatorWithFooter()}};

    synth::DefaultCardLayouts defaults;
    CardCanvas canvas;
    std::map<juce::String, NodeID> ids;
    int x = 0;
    for (const auto& [type, layout] : layouts) {
        defaults.add(type, layout, 1);
        ids[type] = canvas.add(synth::AIStateMapper::createModule(type), x, 0, layout);
        x += 400;
    }
    canvas.editor.updateComponents();
    for (const auto& [type, id] : ids) {
        SCOPED_TRACE(type.toStdString());
        const auto estimate = synth::measureDataDrivenCardSizeWith(type, defaults);
        ASSERT_TRUE(estimate.has_value());
        auto* card = canvas.card(id);
        EXPECT_EQ(*estimate, juce::Point<int>(card->getWidth(), card->getHeight()));
        const auto g = synth::cardbody::BodyGeometry::forCardWidth(card->getWidth());
        EXPECT_EQ(card->getCardBody()->layout(100, g, false), card->getCardBody()->layout(100, g, true));
    }
}
