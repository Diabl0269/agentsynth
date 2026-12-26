#include "EQCompare.h"

#include "EQComparePopover.h"
#include "EQCompareText.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PopupHost.h"
#include "UI/ModuleViews/EQHintLine.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr int kButtonPadX = 10;
constexpr int kIconWidth = 14;
constexpr int kIconGap = 6;
constexpr int kChevronWidth = 8;
constexpr const char* kNoChannelNotice = "This EQ plays into no single channel, so it is heard at its own output.";

juce::Font compareButtonFont() { return synth::theme::AppLookAndFeel::uiFont(12.0f); }

int widthOfText(const juce::String& text) {
    return (int)std::ceil(juce::GlyphArrangement::getStringWidth(compareButtonFont(), text));
}

// Two overlapping humps on one floor line: two spectra.
juce::Path spectraIcon(juce::Rectangle<float> area) {
    juce::Path humps;
    humps.startNewSubPath(1.0f, 10.0f);
    humps.cubicTo(3.0f, 10.0f, 3.0f, 3.0f, 5.0f, 3.0f);
    humps.cubicTo(7.0f, 3.0f, 7.0f, 10.0f, 9.0f, 10.0f);
    humps.startNewSubPath(5.0f, 10.0f);
    humps.cubicTo(7.0f, 10.0f, 7.0f, 5.0f, 9.0f, 5.0f);
    humps.cubicTo(11.0f, 5.0f, 11.0f, 10.0f, 13.0f, 10.0f);
    humps.applyTransform(juce::AffineTransform::translation(area.getX(), area.getCentreY() - 6.5f));
    return humps;
}
} // namespace

EQCompareButton::EQCompareButton()
    : juce::Button("Compare") {
    setComponentID("eqCompare");
    setWantsKeyboardFocus(true);
    setTooltip("Draw other tracks behind the curve and mark where they clash with this one");
    setDescription("Opens the list of tracks to draw behind the curve");
    setCount(0);
}

int EQCompareButton::idealWidth() {
    return 2 * kButtonPadX + kIconWidth + kIconGap + widthOfText(compareButtonText(88)) + kIconGap + kChevronWidth;
}

void EQCompareButton::setCount(int ticked) {
    const auto text = compareButtonText(ticked);
    setToggleState(ticked > 0, juce::dontSendNotification);
    setTitle(ticked > 0 ? "Compare, " + trackCountText(ticked) : text);
    setButtonText(text);
    repaint();
}

void EQCompareButton::setOpen(bool open) {
    if (open == open_)
        return;
    open_ = open;
    repaint();
}

void EQCompareButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& colors = theme.colors;
    const auto ease = ButtonStateEase::update(*this, highlighted, down);
    const auto box = getLocalBounds().toFloat().reduced(0.5f);
    const float corner = juce::jmin(7.0f, theme.metrics.cornerRadius);
    g.setColour(colors.surfaceHi);
    g.fillRoundedRectangle(box, corner);
    g.setColour(colors.accent.withAlpha(0.14f * ease.on));
    g.fillRoundedRectangle(box, corner);
    g.setColour(colors.textPrimary.withAlpha(0.06f * ease.hover + 0.06f * ease.press));
    g.fillRoundedRectangle(box, corner);
    g.setColour(colors.border.interpolatedWith(colors.accent, juce::jmax(ease.on, open_ ? 1.0f : 0.0f)));
    g.drawRoundedRectangle(box, corner, open_ ? 2.0f : 1.0f);

    auto area = getLocalBounds().reduced(kButtonPadX, 0);
    g.setColour(colors.textPrimary);
    g.strokePath(spectraIcon(area.removeFromLeft(kIconWidth).toFloat()), juce::PathStrokeType(1.3f));
    area.removeFromLeft(kIconGap);
    const auto chevron = area.removeFromRight(kChevronWidth).toFloat().withSizeKeepingCentre(kChevronWidth, 5.0f);
    g.setFont(compareButtonFont());
    g.drawText(getButtonText(), area, juce::Justification::centredLeft, false);
    juce::Path arrow;
    arrow.startNewSubPath(chevron.getX() + 1.0f, chevron.getY() + 0.5f);
    arrow.lineTo(chevron.getCentreX(), chevron.getBottom() - 0.5f);
    arrow.lineTo(chevron.getRight() - 1.0f, chevron.getY() + 0.5f);
    g.setColour(colors.textMuted);
    g.strokePath(arrow, juce::PathStrokeType(1.4f));
    paintFocusRing(g, getLocalBounds().toFloat(), *this, corner);
}

EQCompare::EQCompare(juce::Component& window, EQCurveComponent& curve, EQHintLine& hint, EqCompareSource& source,
                     const juce::String& eqUuid)
    : window_(window)
    , curve_(curve)
    , hint_(hint)
    , model_(std::make_shared<EQCompareModel>(source, eqUuid))
    , layer_(std::make_unique<EQCompareLayer>(curve, model_))
    , slot_(std::make_unique<PopoverSlot>()) {
    window_.addAndMakeVisible(*layer_);
    window_.addAndMakeVisible(button_);
    button_.onClick = [this] { openList(); };
    synth::testmode::setStateProvider(button_, [this](juce::DynamicObject& into) {
        into.setProperty("text", button_.getButtonText());
        into.setProperty("count", (int)model_->compared().size());
        into.setProperty("open", slot_->isOpen());
    });
    model_->addListener(this);
}

EQCompare::~EQCompare() {
    model_->removeListener(this);
    if (watchedList_ != nullptr)
        watchedList_->removeComponentListener(this);
    if (auto* box = slot_->box())
        box->removeKeyListener(this);
    slot_->close(); // the list leaves with its fade, not with the window's pop
}

juce::Rectangle<int> EQCompare::layOut(juce::Rectangle<int> slot) {
    layer_->setBounds(curve_.getBounds());
    button_.setBounds(slot.removeFromLeft(std::min(slot.getWidth(), EQCompareButton::idealWidth())));
    slot.removeFromLeft(std::min(slot.getWidth(), kIconGap));
    return slot;
}

void EQCompare::compareChanged() {
    const int ticked = (int)model_->compared().size();
    button_.setCount(ticked);
    hint_.setNotice(ticked > 0 && model_->channels().noSingleChannel ? kNoChannelNotice : juce::String());
}

void EQCompare::openList() {
    PopoverOptions options;
    options.trigger = &button_;
    const auto result = slot_->open([this] { return std::make_unique<EQComparePopover>(model_); },
                                    button_.getScreenBounds(), nullptr, options);
    if (result != PopoverSlot::Result::Opened || slot_->content() == nullptr)
        return;
    if (slot_->box() != nullptr)
        slot_->box()->addKeyListener(this);
    watchedList_ = slot_->content();
    watchedList_->addComponentListener(this);
    button_.setOpen(true);
    juce::MessageManager::callAsync([list = juce::Component::SafePointer<juce::Component>(slot_->content())] {
        if (auto* open = dynamic_cast<EQComparePopover*>(list.getComponent()))
            open->focusFirstRow();
    });
}

void EQCompare::componentBeingDeleted(juce::Component&) { button_.setOpen(false); }

// The list is a window of its own: undo, redo and play still reach the app through the EQ window. Escape is the list's
// own (the box closes it), so it never also closes the EQ window.
bool EQCompare::keyPressed(const juce::KeyPress& key, juce::Component*) {
    return !key.isKeyCode(juce::KeyPress::escapeKey) && window_.keyPressed(key);
}

} // namespace synth::ui
