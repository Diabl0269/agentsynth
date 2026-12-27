// MacroCardHeader.cpp -- the folded macro card's header: the name and its editor, the bypass and mute dots, and the two
// chips at the right end (Edit on a card with a face, the fold arrow on every card). MacroCardComponent is declared in
// MacroCardComponent.h. docs/layout/macro-cards.md#the-header.

#include "MacroCardHeader.h"

#include "MacroCardComponent.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CardLayoutEditor/OnCard/MacroFaceEditor.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/IconGlyphs.h"

namespace {

// A header button: it acts and holds no state, its tooltip names the key that does the same (as bound now), and a right
// press on it is the card's, whose menu opens there as anywhere else on the header.
class HeaderChip final : public synth::ui::CardIconToggle {
public:
    HeaderChip(Glyph glyph, const juce::String& name, const juce::String& explanation, juce::String actionId,
               MacroCardComponent& card)
        : CardIconToggle(glyph, name, explanation)
        , actionId_(std::move(actionId))
        , card_(card) {
        setClickingTogglesState(false);
        setMouseClickGrabsKeyboardFocus(false);
    }

    juce::String getTooltip() override {
        const auto* shortcuts = synth::ui::shortcutsReachableFrom(this);
        const auto key = shortcuts != nullptr ? shortcuts->getBinding(actionId_) : juce::KeyPress();
        return synth::ui::formatShortcutHint(CardIconToggle::getTooltip(),
                                             key.isValid() ? ShortcutManager::keyPressToDisplayString(key)
                                                           : juce::String());
    }

    void mouseDown(const juce::MouseEvent& e) override {
        menuPress_ = e.mods.isRightButtonDown();
        if (menuPress_)
            card_.mouseDown(e.getEventRelativeTo(&card_));
        else
            CardIconToggle::mouseDown(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!menuPress_)
            CardIconToggle::mouseDrag(e);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!std::exchange(menuPress_, false))
            CardIconToggle::mouseUp(e);
    }

private:
    juce::String actionId_;
    MacroCardComponent& card_;
    bool menuPress_ = false;
};

// Off draws nothing, On a solid dot, Mixed a half-filled one.
void paintToggleBadge(juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour colour,
                      GraphEditor::MacroToggleState state) {
    if (state == GraphEditor::MacroToggleState::AllOff)
        return;
    g.setColour(colour);
    if (state == GraphEditor::MacroToggleState::AllOn) {
        g.fillEllipse(bounds);
        return;
    }
    {
        juce::Graphics::ScopedSaveState clipGuard(g);
        g.reduceClipRegion(juce::Rectangle<int>((int)bounds.getX(), (int)bounds.getY(),
                                                (int)(bounds.getWidth() * 0.5f) + 1, (int)bounds.getHeight() + 1));
        g.fillEllipse(bounds);
    }
    g.drawEllipse(bounds, 1.2f);
}

constexpr int kTitleRowHeight = 20;
constexpr int kTitleGap = 6; // between the name and the first dot's slot

} // namespace

void macro_card::paintTitleIcon(juce::Graphics& g, synth::MacroFaceHeader::Icon icon, juce::Rectangle<float> area,
                                juce::Colour ink) {
    using Icon = synth::MacroFaceHeader::Icon;
    const auto at = [&area](float x, float y) {
        return juce::Point<float>(area.getX() + x * area.getWidth(), area.getY() + y * area.getHeight());
    };
    if (icon == Icon::Wave) {
        synth::theme::paintGlyph(g, synth::theme::Glyph::ShapeSine, area, ink);
        return;
    }
    juce::Path shape;
    if (icon == Icon::Bolt) {
        shape.startNewSubPath(at(0.62f, 0.02f));
        shape.lineTo(at(0.18f, 0.58f));
        shape.lineTo(at(0.48f, 0.58f));
        shape.lineTo(at(0.38f, 0.98f));
        shape.lineTo(at(0.82f, 0.4f));
        shape.lineTo(at(0.52f, 0.4f));
        shape.closeSubPath();
    } else if (icon == Icon::Star) {
        shape.addStar(area.getCentre(), 5, area.getWidth() * 0.22f, area.getWidth() * 0.5f);
    }
    g.setColour(ink);
    g.fillPath(shape);
}

// While the card glides to the height a new title size gives it, the strip is as far along as the card's own edge is:
// one clock, so the jacks, their cables and the body move with the card.
int MacroCardComponent::titleStrip() const {
    if (!stripGlide_.has_value())
        return macro_face::titleStripFor(faceHeader().title);
    const auto& glide = *stripGlide_;
    const float along =
        juce::jlimit(0.0f, 1.0f, (float)(getHeight() - glide.fromHeight) / (float)(glide.toHeight - glide.fromHeight));
    return juce::roundToInt((float)glide.fromStrip + along * (float)(glide.toStrip - glide.fromStrip));
}

synth::MacroFaceHeader MacroCardComponent::faceHeader() const {
    const auto* macro = owner.getMacros().find(macroId);
    return macro != nullptr && macro->shownFace() != nullptr ? macro->shownFace()->header : synth::MacroFaceHeader();
}

int MacroCardComponent::headerCentreY() const {
    return editButton_ != nullptr ? titleStrip() / 2 : macro_card::kPlainHeaderCentreY;
}

void MacroCardComponent::makeFoldButton() {
    auto button =
        std::make_unique<HeaderChip>(synth::ui::CardIconToggle::Glyph::fold, synth::ui::actiontext::kShowModulesInside,
                                     synth::ui::actiontext::kShowModulesInside, "collapseMacro", *this);
    button->setComponentID("foldArrow");
    button->onClick = [this] { foldButtonClicked(); };
    addAndMakeVisible(*button);
    foldButton_ = std::move(button);
}

// Opening the macro takes this card off the canvas, so whoever pressed the arrow with a key is handed the canvas, where
// the macro stays selected.
void MacroCardComponent::foldButtonClicked() {
    auto& editor = owner;
    const auto id = macroId;
    const bool byKey = foldButton_->hasKeyboardFocus(true);
    editor.commitAnyOpenTitleRename();
    finishRename(true);
    closeOwnPortPanel();
    editor.getMacroController().setMacroCollapsed(id, false); // this card may be gone after it
    if (byKey)
        editor.grabKeyboardFocus();
}

// The card's own button, like the Poly pill: it is there while the card draws a face. It opens the Edit Layout the
// right-click menu opens; the "cardOpenEditor" key reaches it from the card (CanvasCardKeyboard).
void MacroCardComponent::syncEditButton() {
    if (editButton_ != nullptr)
        return;
    auto button = std::make_unique<HeaderChip>(synth::ui::CardIconToggle::Glyph::edit, synth::ui::actiontext::kEditFace,
                                               synth::ui::actiontext::kEditFaceTip, "cardOpenEditor", *this);
    button->setComponentID("editFace");
    button->onClick = [this] {
        finishRename(true);
        synth::ui::openMacroFaceEditor(owner, macroId);
    };
    addAndMakeVisible(*button);
    editButton_ = std::move(button);
}

void MacroCardComponent::placeHeaderButtons() {
    const int centreY = headerCentreY();
    if (foldButton_ != nullptr)
        foldButton_->setBounds(synth::ui::cardHeaderChipBounds(getWidth(), macro_card::kFoldSlot, centreY));
    if (editButton_ != nullptr)
        editButton_->setBounds(synth::ui::cardHeaderChipBounds(getWidth(), macro_card::kEditSlot, centreY));
}

juce::Rectangle<float> MacroCardComponent::getToggleBadgeBounds(bool mute) const {
    const int lastSlot = editButton_ != nullptr ? macro_card::kEditSlot : macro_card::kFoldSlot;
    const auto chip = synth::ui::cardChipIn(synth::ui::cardHeaderChipBounds(getWidth(), lastSlot, headerCentreY()));
    const float innerSlotX = chip.getX() - kToggleBadgeGap - kToggleBadgeSize;
    const float x = mute ? innerSlotX : innerSlotX - kToggleBadgeGap - kToggleBadgeSize;
    return {x, chip.getCentreY() - kToggleBadgeSize * 0.5f, kToggleBadgeSize, kToggleBadgeSize};
}

juce::Point<int> MacroCardComponent::headerRoomEnd() const {
    return {(int)getToggleBadgeBounds(false).getX() - kTitleGap, headerCentreY()};
}

// The room for both dots is kept whether or not either is lit, so a long name never runs under them and the
// double-click that renames never lands on them.
juce::Rectangle<int> MacroCardComponent::getTitleRowBounds() const {
    const auto content = getContentArea();
    const int right = juce::jmin(content.getRight(), headerRoomEnd().x);
    return {content.getX(), headerCentreY() - kTitleRowHeight / 2, juce::jmax(0, right - content.getX()),
            kTitleRowHeight};
}

juce::Font MacroCardComponent::titleFont() const {
    const float height =
        editButton_ != nullptr ? macro_face::titleFontHeight(titleStrip()) : macro_card::kPlainTitleHeight;
    return juce::Font(juce::FontOptions(height, juce::Font::bold));
}

int MacroCardComponent::titleIconRoom() const {
    return editButton_ == nullptr || faceHeader().icon == synth::MacroFaceHeader::Icon::None
               ? 0
               : macro_card::kIconSide + macro_card::kIconGap;
}

bool MacroCardComponent::titleIsCut() const {
    const auto* macro = owner.getMacros().find(macroId);
    return macro != nullptr && juce::GlyphArrangement::getStringWidth(titleFont(), macro->name) >
                                   (float)(getTitleRowBounds().getWidth() - titleIconRoom());
}

// Bypass and mute read their state afresh on every paint: the card has no parameter listener of its own, and
// setMacroBypassed / setMacroMuted repaint it after every change.
void MacroCardComponent::paintHeader(juce::Graphics& g, const synth::Macro& macro,
                                     const synth::theme::Colors& themeColors) {
    auto row = getTitleRowBounds();
    if (const int room = titleIconRoom(); room > 0)
        macro_card::paintTitleIcon(g, faceHeader().icon,
                                   row.removeFromLeft(room)
                                       .withSizeKeepingCentre(room, macro_card::kIconSide)
                                       .withWidth(macro_card::kIconSide)
                                       .toFloat(),
                                   themeColors.textPrimary);
    if (nameEditor == nullptr) {
        g.setColour(themeColors.textPrimary);
        g.setFont(titleFont());
        g.drawText(macro.name.isNotEmpty() ? macro.name : "Macro", row, juce::Justification::centredLeft);
    }
    paintToggleBadge(g, getToggleBadgeBounds(false), themeColors.warning,
                     owner.getMacroController().macroBypassState(macro.id));
    paintToggleBadge(g, getToggleBadgeBounds(true), themeColors.error,
                     owner.getMacroController().macroMuteState(macro.id));
}

void MacroCardComponent::beginRename() {
    finishRename(false);
    const auto* macro = owner.getMacros().find(macroId);
    if (macro == nullptr)
        return;

    nameEditor = std::make_unique<juce::TextEditor>("macroNameEditor");
    nameEditor->setMultiLine(false);
    nameEditor->setReturnKeyStartsNewLine(false);
    nameEditor->setJustification(juce::Justification::centredLeft);
    nameEditor->setFont(titleFont());
    nameEditor->setText(macro->name, juce::dontSendNotification);
    constexpr int kHeight = 22;
    const int left = 6 + titleIconRoom();
    nameEditor->setBounds(left, headerCentreY() - kHeight / 2, headerRoomEnd().x - left, kHeight);
    nameEditor->onReturnKey = [this] { finishRename(true); };
    nameEditor->onEscapeKey = [this] { finishRename(false); };
    nameEditor->onFocusLost = [this] { finishRename(true); };
    addAndMakeVisible(*nameEditor);
    nameEditor->selectAll();
    nameEditor->grabKeyboardFocus();
}
