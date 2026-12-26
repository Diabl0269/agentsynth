#include "SongChangeOffer.h"
#include "CardActionRow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"
#include "UI/Theme/ReadableText.h"

namespace synth {

using Action = SongChangeOfferView::Action;

namespace {

constexpr int kPadX = 10;
constexpr int kPadY = 8;
constexpr int kRowGap = 5;
constexpr int kRowLabelWidth = 52;
constexpr float kOfferCorner = 8.0f;

juce::Font offerFont() { return juce::Font(12.0f); }

int textHeight(const juce::String& text, int width) {
    juce::AttributedString words;
    words.append(text, offerFont());
    juce::TextLayout layout;
    layout.createLayout(words, (float)juce::jmax(20, width));
    return juce::jmax(16, (int)std::ceil(layout.getHeight()) + 1);
}

void styleOfferLabel(juce::Label& label) {
    label.setFont(offerFont());
    label.setBorderSize({});
    label.setMinimumHorizontalScale(1.0f);
    label.setJustificationType(juce::Justification::topLeft);
    label.setInterceptsMouseClicks(false, false);
}

} // namespace

juce::String SongChangeOfferView::spoken() const {
    juce::StringArray parts;
    if (working)
        parts.add("Working out what changes");
    for (const auto& row : rows)
        parts.add(row.label + ": " + row.value);
    if (message.isNotEmpty())
        parts.add(message);
    for (const auto& button : {primary, middle, secondary})
        if (button.isNotEmpty())
            parts.add(button);
    return parts.joinIntoString(". ");
}

SongChangeOffer::SongChangeOffer() {
    setComponentID("songChangeOffer");
    setTitle("Change to this song");
    for (auto* label : {&requestLabel_, &messageLabel_}) {
        styleOfferLabel(*label);
        addChildComponent(*label);
    }
    messageLabel_.setComponentID("songChangeMessage");
    addChildComponent(dots_);
    struct Named {
        juce::TextButton& button;
        const char* id;
        Action action;
    };
    for (const auto& named :
         {Named{primary_, "songChangeConfirm", Action::primary}, Named{middle_, "songChangeKeepMine", Action::middle},
          Named{secondary_, "songChangeKeepSong", Action::secondary}}) {
        named.button.setComponentID(named.id);
        named.button.onClick = [this, action = named.action] {
            if (onAction)
                onAction(view_.serial, action);
        };
        addChildComponent(named.button);
    }
    addChildComponent(was_);
    was_.onFrame = [this] { crossFadeFrame(); };
}

SongChangeOffer::~SongChangeOffer() { dots_.stopPulse(vblank_); }

std::unique_ptr<juce::AccessibilityHandler> SongChangeOffer::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}

juce::TextButton& SongChangeOffer::buttonForTesting(Action action) {
    return action == Action::primary ? primary_ : action == Action::middle ? middle_ : secondary_;
}

// A box that is already open cross-fades from a picture of the old content; the height goes with it, so the rows
// below glide.
void SongChangeOffer::setView(const SongChangeOfferView& next) {
    if (next == view_)
        return;
    const bool hadKeys = hasKeyboardFocus(true);
    const bool visible = isVisible() && getWidth() > 0 && getHeight() > 0;
    if (visible && synth::ui::FadeVisibility::canAnimateIn(this)) {
        heightFrom_ = (float)getHeight();
        was_.show(createComponentSnapshot(getLocalBounds()));
    }
    view_ = next;
    setDescription(view_.spoken());
    requestLabel_.setText("You: " + view_.request, juce::dontSendNotification);
    requestLabel_.setVisible(view_.request.isNotEmpty());
    messageLabel_.setText(view_.working ? juce::String::fromUTF8("Working out what changes\xE2\x80\xA6")
                                        : view_.message,
                          juce::dontSendNotification);
    messageLabel_.setVisible(messageLabel_.getText().isNotEmpty());
    dots_.setVisible(view_.working);
    dots_.stopPulse(vblank_);
    if (view_.working)
        dots_.startPulse(vblank_);
    rebuildRows();
    auto show = [](juce::TextButton& button, const juce::String& text, const juce::String& tooltip) {
        button.setButtonText(text);
        button.setTitle(text);
        button.setTooltip(tooltip);
        button.setVisible(text.isNotEmpty());
    };
    show(primary_, view_.primary, view_.primaryTooltip);
    show(middle_, view_.middle, view_.middleTooltip);
    show(secondary_, view_.secondary, view_.secondaryTooltip);
    primary_.setEnabled(view_.primaryEnabled);
    applyColours(*this);
    crossFadeFrame();
    if (hadKeys && view_.question && secondary_.isShowing())
        secondary_.grabKeyboardFocus();
}

void SongChangeOffer::rebuildRows() {
    rows_.clear();
    for (const auto& row : view_.rows) {
        auto labels = std::make_unique<RowLabels>();
        for (auto* label : {&labels->name, &labels->value}) {
            styleOfferLabel(*label);
            addAndMakeVisible(*label);
        }
        labels->name.setText(row.label, juce::dontSendNotification);
        labels->value.setText(row.value, juce::dontSendNotification);
        labels->value.setTitle(row.label);
        rows_.push_back(std::move(labels));
    }
    was_.toFront(false);
}

void SongChangeOffer::crossFadeFrame() {
    const float in = was_.incoming();
    for (auto* child : getChildren())
        if (child != &was_)
            child->setAlpha(in);
    resized();
    if (onHeightChanged)
        onHeightChanged();
}

float SongChangeOffer::shownHeight(int width) {
    const float full = (float)layoutFor(width, false);
    const float in = was_.incoming();
    return in >= 1.0f ? full : heightFrom_ + (full - heightFrom_) * in;
}

void SongChangeOffer::applyColours(const juce::Component& themed) {
    const auto& c = synth::theme::themeOf(themed).colors;
    fill_ = c.surface;
    border_ = c.border.interpolatedWith(c.accent, 0.45f);
    requestLabel_.setColour(juce::Label::textColourId, c.textMuted);
    messageLabel_.setColour(juce::Label::textColourId, view_.warning ? c.warning : c.textPrimary);
    for (auto& row : rows_) {
        row->name.setColour(juce::Label::textColourId, c.textMuted);
        row->value.setColour(juce::Label::textColourId, c.textPrimary);
    }
    primary_.setColour(juce::TextButton::buttonColourId, c.accent);
    primary_.setColour(juce::TextButton::textColourOffId, synth::theme::readableTextOn(c.accent, c.textPrimary));
    synth::theme::applyOutlinedStyle(middle_, c);
    synth::theme::applyOutlinedStyle(secondary_, c);
    repaint();
}

void SongChangeOffer::paint(juce::Graphics& g) {
    const auto box = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(fill_);
    g.fillRoundedRectangle(box, kOfferCorner);
    g.setColour(border_);
    g.drawRoundedRectangle(box, kOfferCorner, 1.0f);
}

void SongChangeOffer::resized() {
    layoutFor(getWidth(), true);
    was_.setBounds(getLocalBounds());
}

int SongChangeOffer::layoutFor(int width, bool apply) {
    const int inner = juce::jmax(60, width - 2 * kPadX);
    int y = kPadY;
    const auto place = [&](juce::Label& label, int x, int w) {
        const int h = textHeight(label.getText(), w);
        if (apply)
            label.setBounds(kPadX + x, y, w, h);
        return h;
    };
    if (view_.request.isNotEmpty())
        y += place(requestLabel_, 0, inner) + kRowGap;
    for (auto& row : rows_) {
        place(row->name, 0, kRowLabelWidth);
        y += place(row->value, kRowLabelWidth, inner - kRowLabelWidth) + kRowGap;
    }
    if (messageLabel_.getText().isNotEmpty()) {
        const int gutter = view_.working ? ThinkingDots::kWidth + 2 * ThinkingDots::kPad + 6 : 0;
        const int h = place(messageLabel_, gutter, inner - gutter);
        if (apply && view_.working) {
            const int size = ThinkingDots::kDotSize + 2 * ThinkingDots::kPad;
            dots_.setBounds(kPadX - ThinkingDots::kPad, y + (16 - size) / 2,
                            ThinkingDots::kWidth + 2 * ThinkingDots::kPad, size);
        }
        y += h + kRowGap;
    }
    y = layoutButtons(inner, y, apply);
    return y - kRowGap + kPadY;
}

// Left to right in Tab order; a button that does not fit starts a new line, so nothing is cut in a narrow chat.
int SongChangeOffer::layoutButtons(int width, int y, bool apply) {
    constexpr int kButtonGap = 6;
    int x = 0;
    bool any = false;
    for (auto* button : {&primary_, &middle_, &secondary_}) {
        if (button->getButtonText().isEmpty())
            continue;
        const int w = juce::jmin(width, synth::ui::cardactions::fitWidth(*button, 10, 56));
        if (x > 0 && x + w > width) {
            x = 0;
            y += kButtonHeight + kRowGap;
        }
        if (!any)
            y += 3;
        any = true;
        if (apply)
            button->setBounds(kPadX + x, y, w, kButtonHeight);
        x += w + kButtonGap;
    }
    return any ? y + kButtonHeight + kRowGap : y;
}

} // namespace synth
