#include "FollowUpRow.h"
#include "CardActionRow.h"
#include "UI/Assistant/ChatPalette.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ReadableText.h"

namespace synth {

namespace {
constexpr int kChipHeight = synth::ui::cardactions::kButtonHeight;
constexpr int kChipGap = synth::ui::cardactions::kButtonGap;
constexpr int kChipPad = 12;
constexpr float kChipFontHeight = 12.0f;
constexpr double kChipBorderContrast = 3.0; // WCAG 1.4.11, against the chat's background
constexpr int kNoteGap = 4;
constexpr int kHeaderGap = 2;        // between the header line and the first chip row
constexpr float kHeaderFont = 11.0f; // the label's size, the same as the "hidden" note beside it
constexpr double kLeaveMs = 120.0;
} // namespace

FollowUpRow::FollowUpRow() {
    setComponentID("followUpRow");
    setTitle("Follow-up suggestions");
    setFocusContainerType(juce::Component::FocusContainerType::focusContainer);
    setInterceptsMouseClicks(false, true);

    for (int i = 0; i < kMaxChips; ++i) {
        auto& button = chips_[(size_t)i];
        button.setComponentID("followUpChip" + juce::String(i));
        button.setTooltip("Send this as your message. It uses 1, like a reply");
        button.onClick = [this, i] {
            auto& pressed = chips_[(size_t)i];
            // The chip stays lit while the row leaves.
            pressed.setToggleState(true, juce::dontSendNotification);
            if (onSend)
                onSend(pressed.getButtonText());
        };
        button.getProperties().set(synth::theme::AppLookAndFeel::kTextFontHeightProperty, kChipFontHeight);
        button.addKeyListener(this);
        addChildComponent(button);
    }

    hide_.setComponentID("followUpHide");
    hide_.setTitle("Hide suggestions");
    hide_.setTooltip("Hide suggestions for this chat (Esc)");
    hide_.setWantsKeyboardFocus(true);
    hide_.onClick = [this] {
        if (onHide)
            onHide();
    };
    hide_.addKeyListener(this);
    addChildComponent(hide_);

    header_.setComponentID("followUpHeader");
    header_.setText("Suggested follow-ups", juce::dontSendNotification);
    header_.setFont(juce::Font(juce::FontOptions(kHeaderFont)));
    header_.setBorderSize(juce::BorderSize<int>(0));
    header_.setMinimumHorizontalScale(1.0f);
    header_.setInterceptsMouseClicks(false, false);
    addChildComponent(header_);

    note_.setComponentID("followUpNote");
    note_.setText("Suggestions hidden for this chat.", juce::dontSendNotification);
    note_.setFont(juce::Font(juce::FontOptions(11.0f)));
    note_.setBorderSize(juce::BorderSize<int>(0));
    note_.setMinimumHorizontalScale(1.0f);
    addChildComponent(note_);

    never_.setComponentID("followUpNever");
    never_.setTooltip("Turn off follow-up suggestions in Preferences, AI");
    never_.setWantsKeyboardFocus(true);
    never_.onClick = [this] {
        if (onNever)
            onNever();
    };
    never_.addKeyListener(this);
    addChildComponent(never_);

    fade_ = std::make_unique<synth::ui::FadeVisibility>(std::initializer_list<juce::Component*>{this});
    fade_->setFadeOutMs(kLeaveMs);
    fade_->onFrame = [this] {
        if (onLayoutChanged)
            onLayoutChanged();
    };
    chipsFade_ = std::make_unique<synth::ui::FadeVisibility>(
        std::initializer_list<juce::Component*>{&chips_[0], &chips_[1], &chips_[2], &hide_, &header_});
    chipsFade_->setFadeOutMs(kLeaveMs);
    noteFade_ = std::make_unique<synth::ui::FadeVisibility>(std::initializer_list<juce::Component*>{&note_, &never_});
    setVisible(false);
}

void FollowUpRow::showChips(int anchor, const std::vector<juce::String>& texts) {
    if (anchor == anchor_ && !noteMode_ && fade_->isShown())
        return;
    reset();
    anchor_ = anchor;
    count_ = juce::jmin(kMaxChips, (int)texts.size());
    for (int i = 0; i < kMaxChips; ++i) {
        auto& button = chips_[(size_t)i];
        const auto text = i < count_ ? texts[(size_t)i] : juce::String();
        button.setButtonText(text);
        button.setTitle(text);
        button.setToggleState(false, juce::dontSendNotification);
        button.setVisible(i < count_);
        button.setAlpha(1.0f);
    }
    hide_.setVisible(true);
    header_.setVisible(true);
    header_.setAlpha(1.0f);
    applyColours();
    fade_->setShown(true);
}

void FollowUpRow::showNote() {
    if (noteMode_)
        return;
    noteMode_ = true;
    chipsFade_->setShown(false);
    noteFade_->setShown(true);
    resized();
}

void FollowUpRow::dismiss() {
    if (fade_->isShown())
        fade_->setShown(false);
}

void FollowUpRow::reset() {
    fade_->snapTo(false);
    chipsFade_->snapTo(false);
    noteFade_->snapTo(false);
    anchor_ = -1;
    count_ = 0;
    noteMode_ = false;
}

std::vector<juce::Component*> FollowUpRow::keyStops() {
    std::vector<juce::Component*> stops;
    if (noteMode_) {
        stops.push_back(&never_);
        return stops;
    }
    for (int i = 0; i < count_; ++i)
        stops.push_back(&chips_[(size_t)i]);
    stops.push_back(&hide_);
    return stops;
}

bool FollowUpRow::keyPressed(const juce::KeyPress& key, juce::Component* origin) {
    if (origin == nullptr || key.getModifiers().isAnyModifierKeyDown())
        return false;
    // Only with the keyboard on the row: anywhere else Escape keeps cancelling a request.
    if (key == juce::KeyPress::escapeKey) {
        if (noteMode_ || !onHide)
            return false;
        onHide();
        return true;
    }
    if (key.getModifiers().isAltDown())
        return false; // Option+arrows step to the neighbouring control (the pane keys)
    if (key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::downKey)) {
        if (!onStep)
            return false;
        onStep(*origin, key.isKeyCode(juce::KeyPress::upKey) ? -1 : 1);
        return true;
    }
    const bool left = key.isKeyCode(juce::KeyPress::leftKey);
    if (!left && !key.isKeyCode(juce::KeyPress::rightKey))
        return false;
    const auto stops = keyStops();
    for (int i = 0; i < (int)stops.size(); ++i)
        if (stops[(size_t)i] == origin) {
            lastKeyTarget_ = stops[(size_t)juce::jlimit(0, (int)stops.size() - 1, i + (left ? -1 : 1))];
            lastKeyTarget_->grabKeyboardFocus();
        }
    return true;
}

void FollowUpRow::applyColours() {
    const auto& c = synth::theme::themeOf(*this).colors;
    for (auto& button : chips_) {
        synth::ui::cardactions::applyOutlinedStyle(button, c);
        // A chip is filled like the song card's pills, so it reads as a button on the chat's background.
        button.setColour(juce::TextButton::buttonColourId, c.surfaceHi);
        button.setColour(juce::ComboBox::outlineColourId,
                         synth::theme::nudgeToContrast(c.border, {c.bg0}, kChipBorderContrast));
        button.setColour(juce::TextButton::buttonOnColourId, c.accent);
        button.setColour(juce::TextButton::textColourOnId, synth::theme::readableTextOn(c.accent, c.textPrimary));
    }
    header_.setColour(juce::Label::textColourId, synth::ui::chatPaletteFor(*this).mutedText);
    note_.setColour(juce::Label::textColourId, synth::ui::chatPaletteFor(*this).mutedText);
}

// The chips flow left to right and wrap when the list is narrow, under a header line: the label at the left and the
// hide button at the right end, so the X has one fixed place whatever the chips do (the board's look B).
int FollowUpRow::layoutFor(int width, bool apply) {
    int x = 0;
    int y = 0;
    auto place = [&](juce::Component& component, int wanted, int gap) {
        const int w = juce::jmin(width, wanted);
        if (x > 0 && x + w > width) {
            x = 0;
            y += kChipHeight + kChipGap;
        }
        if (apply)
            component.setBounds(x, y, w, kChipHeight);
        x += w + gap;
    };
    if (noteMode_) {
        const int textWidth =
            juce::roundToInt(juce::GlyphArrangement::getStringWidth(note_.getFont(), note_.getText())) + 4;
        place(note_, textWidth, kNoteGap);
        place(never_, never_.getIdealWidth(), 0);
        return y + kChipHeight;
    }
    if (apply) {
        hide_.setBounds(width - kChipHeight, 0, kChipHeight, kChipHeight);
        header_.setBounds(0, 0, juce::jmax(0, width - kChipHeight), kChipHeight);
    }
    y = kChipHeight + kHeaderGap;
    for (int i = 0; i < count_; ++i)
        place(chips_[(size_t)i], synth::ui::cardactions::fitWidth(chips_[(size_t)i], kChipPad, 40), kChipGap);
    return y + kChipHeight;
}

int FollowUpRow::heightFor(int width) { return layoutFor(width, false); }

void FollowUpRow::resized() { layoutFor(getWidth(), true); }

} // namespace synth
