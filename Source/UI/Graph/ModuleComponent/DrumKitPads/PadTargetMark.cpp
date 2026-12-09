// PadTargetMark.cpp -- see PadTargetMark.h.
#include "UI/Graph/ModuleComponent/DrumKitPads/PadTargetMark.h"

#include "UI/Graph/CardOutline.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

PadTargetMark::PadTargetMark() {
    setComponentID("padTargetMark");
    setInterceptsMouseClicks(false, false);
    setAccessible(false); // the pad's own name already says what it plays
    setVisible(false);
}

PadTargetMark::~PadTargetMark() = default;

// The ring is a child of the card's own parent (the canvas content), so it follows the canvas zoom and pan like the
// card does. It goes on top of the cards so a neighbour never covers it; it takes no clicks, so the card under it
// still answers.
void PadTargetMark::markCard(juce::Component* card) {
    if (card == nullptr || card->getParentComponent() == nullptr) {
        fade_.setShown(false);
        return;
    }
    auto* canvas = card->getParentComponent();
    if (getParentComponent() != canvas) {
        fade_.snapTo(false);
        canvas->addChildComponent(this);
    }
    setBounds(card->getBounds().expanded(kOutset));
    toFront(false);
    fade_.setShown(true);
}

// The accent ring of the shared card outline (CardOutline.h: it follows the card's own corners), two pixels wide, with
// a faint accent wash just outside it so it reads at a glance on every theme, without filling the card.
void PadTargetMark::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto body = cardBodyRect(getLocalBounds().toFloat().reduced((float)kOutset));
    const float radius = theme.metrics.cornerRadius;
    g.setColour(theme.colors.accent.withAlpha(0.18f));
    g.drawRoundedRectangle(body.expanded(2.5f), radius + 2.5f, 3.0f);
    g.setColour(theme.colors.accent);
    g.drawRoundedRectangle(body.expanded(0.5f), radius + 0.5f, 2.0f);
}

void PadTargetMarks::markCard(juce::Component* card) {
    if (card == marked_.getComponent() && (card == nullptr || marks_[live_]->isShownForTest()))
        return;
    marks_[live_]->markCard(nullptr);
    if (card != nullptr) {
        live_ = 1 - live_;
        marks_[live_]->markCard(card);
    }
    marked_ = card;
}

} // namespace synth::ui
