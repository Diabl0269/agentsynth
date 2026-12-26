// NoteLengthChoiceTests.cpp -- which control each note-length choice of a built-in card gets (the ADSR stage
// divisions a length fader, the Delay time and LFO sync rate a length knob), and that other choices stay plain
// combo boxes.

#include "CardBodyTestHelpers.h"
#include "Modules/ADSRModule.h"
#include "Modules/FX/DelayModule.h"
#include "Modules/LFOModule.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardWidgets/NoteLengthFader.h"
#include "UI/Graph/CardWidgets/NoteLengthKnob.h"
#include "UI/Layout/NoteLengthMenu/NoteLengthBox.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

using namespace cardbody_test;
using synth::ui::NoteLengthBox;

namespace {

juce::AudioParameterChoice* choice(juce::AudioProcessor& module, const juce::String& id) {
    for (auto* param : module.getParameters())
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(param); c != nullptr && c->paramID == id)
            return c;
    return nullptr;
}

NoteLengthBox* boxOf(ModuleComponent& card, const juce::String& id) {
    auto* body = card.getCardBody();
    return body != nullptr ? dynamic_cast<NoteLengthBox*>(body->findWidget(id)) : nullptr;
}

} // namespace

TEST(NoteLengthChoice, TheDelayTimeAndLfoRateDefaultToTheKnobOthersKeepTheBox) {
    CardCanvas canvas;
    const auto delay = canvas.add(std::make_unique<DelayModule>(), 600, 0);
    const auto lfo = canvas.add(std::make_unique<LFOModule>(), 1200, 0);
    canvas.editor.updateComponents();

    struct Case {
        NodeID node;
        const char* param;
    };
    const Case cases[] = {{delay, "timeDiv"}, {lfo, "rateSync"}};
    for (const auto& c : cases) {
        SCOPED_TRACE(c.param);
        auto* card = canvas.card(c.node);
        ASSERT_NE(card, nullptr);
        auto* param = choice(*canvas.processor(c.node), c.param);
        ASSERT_NE(param, nullptr);
        auto* knob = dynamic_cast<synth::ui::NoteLengthKnob*>(card->getCardBody()->findWidget(c.param));
        ASSERT_NE(knob, nullptr) << "the default layout draws the synced time as a length knob";
        EXPECT_EQ(knob->getTextFromValue(knob->getValue()), param->getCurrentChoiceName());
        EXPECT_EQ(card->findMidiLearnableParamForTest(knob), param) << "MIDI Learn works on it as on a knob";
        EXPECT_EQ(card->findMidiLearnableParamForTest(&knob->getPicker()), param);
        // A layout that names no widget for it (an older custom one) still gets the NoteLengthBox.
        EXPECT_EQ(synth::cardBodyKindFor(*param, synth::CardWidget::Auto), synth::CardBodyItem::Kind::Choice);
    }
}

TEST(NoteLengthChoice, OtherChoicesStayPlainComboBoxes) {
    CardCanvas canvas;
    const auto lfo = canvas.add(std::make_unique<LFOModule>(), 0, 0);
    canvas.editor.updateComponents();
    auto* card = canvas.card(lfo);
    ASSERT_NE(card, nullptr);
    auto* shape = card->getCardBody()->findWidget("shape");
    ASSERT_NE(shape, nullptr);
    EXPECT_NE(dynamic_cast<juce::ComboBox*>(shape), nullptr);
    EXPECT_EQ(dynamic_cast<NoteLengthBox*>(shape), nullptr);
}

TEST(NoteLengthChoice, AnAdsrStageDivisionIsANoteLengthFaderThatSharesItsStagesCell) {
    CardCanvas canvas;
    const auto adsr = canvas.add(std::make_unique<ADSRModule>(), 0, 0);
    canvas.editor.updateComponents();
    auto* card = canvas.card(adsr);
    ASSERT_NE(card, nullptr);
    auto* body = card->getCardBody();
    for (const char* id : {"attackDiv", "holdDiv", "decayDiv", "releaseDiv"}) {
        SCOPED_TRACE(id);
        auto* param = choice(*canvas.processor(adsr), id);
        ASSERT_NE(param, nullptr);
        EXPECT_EQ(param->choices.size(), 24);
        EXPECT_EQ(boxOf(*card, id), nullptr) << "a division is a note-length fader, not a NoteLengthBox";
        auto* fader = dynamic_cast<synth::ui::NoteLengthFader*>(body->findWidget(id));
        ASSERT_NE(fader, nullptr);
        EXPECT_EQ(fader->getPicker().getNumSegments(), 3);
        EXPECT_GT(fader->getWidth(), 0);
    }
}

// The fader's S | T | D attachment is the card body's, so a node the graph already freed (a macro delete, an undo)
// does not make the card detach it from a freed parameter when the card goes (a Windows access violation).
TEST(NoteLengthChoice, ACardWhoseNodeIsAlreadyFreedGoesWithoutTouchingTheFreedParameter) {
    CardCanvas canvas;
    const auto adsr = canvas.add(std::make_unique<ADSRModule>(), 0, 0);
    canvas.editor.updateComponents();
    ASSERT_NE(canvas.card(adsr), nullptr);
    ASSERT_NE(dynamic_cast<synth::ui::NoteLengthFader*>(canvas.card(adsr)->getCardBody()->findWidget("attackDiv")),
              nullptr);

    canvas.engine.getGraph().removeNode(adsr); // frees the processor and its parameters; the card stays
    canvas.editor.updateComponents();          // deletes the card: must not detach anything from the freed parameters

    EXPECT_EQ(canvas.card(adsr), nullptr);
}
