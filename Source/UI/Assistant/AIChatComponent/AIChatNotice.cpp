#include "AIChatNotice.h"
#include "AI/UsageSummary.h"
#include "StepIcons.h"
#include "UI/Assistant/ChatPalette.h"

namespace synth {

using Kind = ChatNotice::Kind;

namespace {
constexpr int kIconSide = 16;
constexpr int kButtonRow = 28;

int wrapped(const juce::Label& label, int width) {
    if (label.getText().isEmpty())
        return 0;
    juce::GlyphArrangement glyphs;
    glyphs.addJustifiedText(label.getFont(), label.getText(), 0.0f, 0.0f, (float)juce::jmax(20, width - 4),
                            juce::Justification::left);
    return juce::roundToInt(std::ceil(glyphs.getBoundingBox(0, -1, true).getHeight())) + 4;
}
} // namespace

juce::String ChatNotice::headline() const {
    switch (kind) {
    case Kind::signInRequest:
        return "Sign in to create";
    case Kind::signInContinue:
        return "Sign in to continue";
    case Kind::quotaFree:
        return "You have used this month's " + juce::String(UsageSummary::kFreeMonthlyUses) + " uses";
    case Kind::quotaPro:
        return "You have used all " + juce::String(UsageSummary::kProMonthlyUses) + " Pro uses this month";
    case Kind::failed:
        return noAnswer ? "No answer, try again" : "That request did not go through";
    case Kind::signedInLine:
        return "Signed in. Picking up where you left off.";
    }
    return {};
}

juce::String ChatNotice::body() const {
    switch (kind) {
    case Kind::quotaFree:
        return (refillDate.isEmpty() ? juce::String("They refill next month.") : "They refill on " + refillDate + ".") +
               " With Pro you get " + juce::String(UsageSummary::kProMonthlyUses) +
               " a month, and this message goes through right away.";
    case Kind::quotaPro:
        return "We do not offer more than " + juce::String(UsageSummary::kProMonthlyUses) +
               " yet. Tell us you need more and we will open bigger plans sooner. Your uses refill " +
               (refillDate.isEmpty() ? juce::String("next month.") : "on " + refillDate + ".");
    case Kind::failed:
        if (message.isNotEmpty())
            return message;
        return noAnswer
                   ? "Synthy did not get an answer to this one. Your message is kept, so try again when you are ready."
                   : "Synthy could not reach the server. Nothing was spent, so try again when you are ready.";
    default:
        return {};
    }
}

juce::String ChatNotice::smallText() const {
    if (isLimit())
        return "This try used nothing. Your message is kept.";
    if (kind == Kind::signInRequest)
        return "Your request waits here. Nothing is sent until you sign in. A free account has " +
               juce::String(UsageSummary::kFreeMonthlyUses) + " uses a month.";
    if (kind == Kind::signInContinue)
        return reason;
    return {};
}

AIChatNotice::AIChatNotice(std::shared_ptr<ChatNotice> notice, Actions actions)
    : SongCardBase(notice->fadeInPending)
    , notice_(std::move(notice))
    , actions_(std::move(actions)) {
    notice_->fadeInPending = false;
    const auto kind = notice_->kind;
    setComponentID("chatNotice");
    primary_.setComponentID("noticePrimary");
    secondary_.setComponentID("noticeSecondary");
    setTitle(notice_->headline());
    setDescription((notice_->body() + " " + notice_->smallText()).trim());

    // The signed-out request's button says its headline, so it has no headline line of its own.
    headline_.setText(kind == Kind::signInRequest ? juce::String() : notice_->headline(), juce::dontSendNotification);
    body_.setText(notice_->body(), juce::dontSendNotification);
    small_.setText(notice_->smallText(), juce::dontSendNotification);
    meta_.setText(kind == Kind::signInRequest ? juce::String("Uses 7")
                  : kind == Kind::failed      ? notice_->reason
                                              : juce::String(),
                  juce::dontSendNotification);
    if (kind == Kind::quotaPro) {
        extraTitle_.setText("Extra usage", juce::dontSendNotification);
        extraBody_.setText("Buy more uses when you need them, without changing plan.", juce::dontSendNotification);
        extraTag_.setText("Coming soon", juce::dontSendNotification);
    }
    headline_.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    body_.setFont(juce::Font(juce::FontOptions(12.0f)));
    for (auto* label : {&meta_, &small_, &extraBody_})
        label->setFont(juce::Font(juce::FontOptions(11.0f)));
    extraTitle_.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    extraTag_.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    extraTag_.setJustificationType(juce::Justification::centredRight);
    if (kind == Kind::signedInLine)
        headline_.setJustificationType(juce::Justification::centred);
    for (auto* label : {&headline_, &body_, &meta_, &small_, &extraTitle_, &extraBody_, &extraTag_}) {
        label->setMinimumHorizontalScale(1.0f);
        label->setBorderSize(juce::BorderSize<int>(0));
        label->setInterceptsMouseClicks(false, false);
        addChildComponent(*label);
        label->setVisible(label->getText().isNotEmpty());
    }
    setUpButtons();
}

void AIChatNotice::setUpButtons() {
    using Glyph = synth::theme::Glyph;
    auto set = [this](GlyphTextButton& button, const juce::String& text, const juce::String& tip,
                      std::optional<Glyph> glyph, std::function<void()>& action) {
        button.setButtonText(text);
        button.setTitle(text);
        button.setTooltip(tip);
        button.setGlyph(glyph);
        button.setEnabled(!notice_->busy);
        button.onClick = [&action] {
            if (action)
                action();
        };
        addAndMakeVisible(button);
    };
    switch (notice_->kind) {
    case Kind::signInRequest:
        set(primary_, "Sign in to create", "Sign in, then this request goes out", Glyph::Person, actions_.primary);
        break;
    case Kind::signInContinue:
        set(primary_, "Sign in", "Sign in, then your message is sent", Glyph::Person, actions_.primary);
        break;
    case Kind::quotaFree:
        set(primary_, "Upgrade to Pro", "See Pro plans in your browser", std::nullopt, actions_.primary);
        set(secondary_, "Send again", "Sends once you have uses again", Glyph::Send, actions_.secondary);
        secondary_.setEnabled(notice_->canSendAgain && !notice_->busy);
        break;
    case Kind::quotaPro:
        set(primary_, "Leave feedback", "Write to us from inside the app", std::nullopt, actions_.primary);
        set(secondary_, "Email us", "Opens your mail app", std::nullopt, actions_.secondary);
        break;
    case Kind::failed:
        set(primary_, "Try again", "Send the same request again", Glyph::Retry, actions_.primary);
        break;
    case Kind::signedInLine:
        break;
    }
}

juce::Colour AIChatNotice::stateColour() const {
    const auto& c = colours();
    if (notice_->isLimit())
        return c.error;
    if (notice_->kind == Kind::failed)
        return c.warning;
    return c.accent;
}

void AIChatNotice::applyColours() {
    const auto& c = colours();
    const auto muted = synth::ui::chatPaletteFor(*this).mutedText;
    for (auto* label : {&headline_, &body_, &extraTitle_})
        label->setColour(juce::Label::textColourId, c.textPrimary);
    for (auto* label : {&meta_, &small_, &extraBody_, &extraTag_})
        label->setColour(juce::Label::textColourId, muted);
    if (notice_->kind == Kind::signedInLine)
        headline_.setColour(juce::Label::textColourId, muted);
    const auto palette = synth::ui::chatPaletteFor(*this);
    const bool upgrade = notice_->kind == Kind::quotaFree;
    const auto fill = upgrade ? palette.upgradeFill : c.accent;
    primary_.setColour(juce::TextButton::buttonColourId, fill);
    primary_.setColour(juce::TextButton::textColourOffId,
                       upgrade ? palette.upgradeText : synth::theme::readableTextOn(c.accent, c.textPrimary));
}

void AIChatNotice::parentHierarchyChanged() {
    SongCardBase::parentHierarchyChanged();
    applyColours();
}

void AIChatNotice::focusRetry() {
    if ((notice_->kind == Kind::failed || notice_->kind == Kind::signInContinue) && primary_.isShowing())
        primary_.grabKeyboardFocus();
}

void AIChatNotice::paint(juce::Graphics& g) {
    const auto& c = colours();
    if (notice_->kind == Kind::signedInLine) {
        // The done tick, just left of the centred words.
        const int words =
            juce::roundToInt(juce::GlyphArrangement::getStringWidth(headline_.getFont(), headline_.getText()));
        const float x = (float)juce::jmax(0, (getWidth() - words) / 2 - kIconSide);
        synth::ui::paintStepIcon(g, {x, (float)(headline_.getBounds().getCentreY() - 6), 12.0f, 12.0f},
                                 synth::songsteps::StepKind{} /* plan */, synth::ui::StepIconState::done, 0.0f,
                                 c.success);
        return;
    }
    const auto b = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(c.surface);
    g.fillRoundedRectangle(b, 8.0f);
    g.setColour(notice_->kind == Kind::signInRequest ? c.border : stateColour().withAlpha(0.6f));
    g.drawRoundedRectangle(b, 8.0f, 1.0f);
    // The mark: a ring with an exclamation stroke, in the state's colour.
    if (notice_->isError()) {
        const juce::Rectangle<float> icon((float)kPadding, (float)kPadding, (float)kIconSide, (float)kIconSide);
        g.setColour(stateColour());
        g.drawEllipse(icon.reduced(1.0f), 1.5f);
        g.fillRoundedRectangle(icon.getCentreX() - 1.0f, icon.getY() + 4.0f, 2.0f, 5.0f, 1.0f);
        g.fillEllipse(icon.getCentreX() - 1.25f, icon.getY() + 10.5f, 2.5f, 2.5f);
    }
    if (!extraBox_.isEmpty()) {
        juce::Path box, dashed;
        box.addRoundedRectangle(extraBox_.toFloat().reduced(0.5f), 6.0f);
        const float dashes[] = {3.0f, 3.0f};
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, box, dashes, 2);
        g.setColour(c.textMuted.withAlpha(0.7f));
        g.fillPath(dashed);
    }
}

int AIChatNotice::layoutFor(int width, bool apply) {
    auto place = [apply](juce::Component& component, juce::Rectangle<int> bounds) {
        if (apply)
            component.setBounds(bounds);
    };
    if (notice_->kind == Kind::signedInLine) {
        const int h = juce::jmax(18, wrapped(headline_, width - 2 * kIconSide));
        place(headline_, {kIconSide, 0, juce::jmax(20, width - 2 * kIconSide), h});
        return h;
    }
    const int left = kPadding + (notice_->isError() ? kIconSide + kGap : 0);
    const int inner = juce::jmax(60, width - left - kPadding);
    int y = kPadding;
    for (auto* label : {&headline_, &body_}) {
        if (label->getText().isEmpty())
            continue;
        const int h = wrapped(*label, inner);
        place(*label, {left, y, inner, h});
        y += h + 4;
    }
    if (primary_.getButtonText().isNotEmpty()) {
        y += 4;
        int x = left;
        const int first = juce::jmin(inner, primary_.fitWidth());
        place(primary_, {x, y, first, kButtonRow});
        x += first + kGap;
        if (secondary_.getButtonText().isNotEmpty()) {
            if (x + secondary_.fitWidth() > left + inner) {
                x = left;
                y += kButtonRow + 4;
            }
            place(secondary_, {x, y, juce::jmin(inner, secondary_.fitWidth()), kButtonRow});
        } else if (meta_.getText().isNotEmpty()) {
            // Beside the button when it fits on one line there, else under it.
            const int need = juce::roundToInt(juce::GlyphArrangement::getStringWidth(meta_.getFont(), meta_.getText()));
            if (x + need + 4 <= left + inner) {
                place(meta_, {x, y, left + inner - x, kButtonRow});
            } else {
                y += kButtonRow + 4;
                const int h = wrapped(meta_, inner);
                place(meta_, {left, y, inner, h});
                y += h - kButtonRow;
            }
        }
        y += kButtonRow + kGap;
    }
    extraBox_ = {};
    if (extraTitle_.getText().isNotEmpty()) {
        const int boxInner = inner - 16;
        const int bodyHeight = wrapped(extraBody_, boxInner);
        const juce::Rectangle<int> box(left, y, inner, bodyHeight + 30);
        if (apply)
            extraBox_ = box;
        place(extraTitle_, {left + 8, y + 7, boxInner - 80, 16});
        place(extraTag_, {box.getRight() - 88, y + 7, 80, 16});
        place(extraBody_, {left + 8, y + 24, boxInner, bodyHeight});
        y = box.getBottom() + kGap;
    }
    if (small_.getText().isNotEmpty()) {
        const int h = wrapped(small_, inner);
        place(small_, {left, y, inner, h});
        y += h + 4;
    }
    return y + kPadding - 4;
}

juce::String AIChatNotice::allTextForTesting() const {
    juce::StringArray parts;
    for (const auto* label : {&headline_, &body_, &meta_, &small_, &extraTitle_, &extraBody_, &extraTag_})
        if (label->getText().isNotEmpty())
            parts.add(label->getText());
    for (const auto* button : {&primary_, &secondary_})
        if (button->getButtonText().isNotEmpty())
            parts.add(button->getButtonText());
    return parts.joinIntoString("\n");
}

} // namespace synth
