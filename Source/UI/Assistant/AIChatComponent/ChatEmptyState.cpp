#include "ChatEmptyState.h"
#include "AIChatComponent.h"
#include "Branding.h"
#include "StepIcons.h"
#include "StudioGlow.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ControlEdge.h"
#include <BinaryData.h>

namespace synth {

namespace {

constexpr float kGreetingFont = 17.0f;
constexpr float kBodyFont = 12.5f;
constexpr float kPrivacyFont = 11.0f;
constexpr int kGreetingHeight = 24;
constexpr int kGap = 8;
constexpr int kMinMascot = 48;

const char* kBody = "Tell me an idea: a sound, a groove or a whole song. I build it in your project, and you can "
                    "change anything after.";

struct StarterSpec {
    const char* text;
    songsteps::StepKind kind;
};

const StarterSpec kSpecs[ChatEmptyState::kStarters] = {
    {"A dark techno track at 132 BPM", songsteps::StepKind::sections},
    {"A warm pad with slow movement", songsteps::StepKind::module},
    {"Explain what this patch does", songsteps::StepKind::modulation}};

juce::Image mascotFor(float pixelScale) {
    const bool big = pixelScale > 1.0f;
    return big ? juce::ImageCache::getFromMemory(BinaryData::agentsynthlogotransparent256_png,
                                                 BinaryData::agentsynthlogotransparent256_pngSize)
               : juce::ImageCache::getFromMemory(BinaryData::agentsynthlogotransparent128_png,
                                                 BinaryData::agentsynthlogotransparent128_pngSize);
}

} // namespace

// A plain juce::Button: Return and click press it, Space stays the transport's.
class ChatEmptyState::Starter : public juce::Button {
public:
    explicit Starter(const StarterSpec& spec)
        : juce::Button(spec.text)
        , kind_(spec.kind) {
        setButtonText(spec.text);
        setTitle(spec.text);
        setTooltip("Put this in the chat box");
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void paintButton(juce::Graphics& g, bool hot, bool down) override {
        const auto& theme = synth::theme::themeOf(*this);
        const auto& c = theme.colors;
        const auto b = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(down ? c.surfaceHi.brighter(0.05f) : (hot ? c.surfaceHi : c.surface));
        g.fillRoundedRectangle(b, 8.0f);
        g.setColour(hot ? c.accent.withAlpha(0.7f) : synth::theme::controlEdge(c, c.surface));
        g.drawRoundedRectangle(b, 8.0f, 1.0f);
        const auto icon = juce::Rectangle<float>(10.0f, b.getCentreY() - 10.0f, 20.0f, 20.0f);
        synth::ui::paintStepIcon(g, icon, kind_, synth::ui::StepIconState::still, 0.0f,
                                 synth::ui::stepKindColour(c, kind_));
        g.setColour(c.textPrimary);
        g.setFont(juce::Font(juce::FontOptions(13.0f)));
        g.drawText(getButtonText(), getLocalBounds().withTrimmedLeft(38).withTrimmedRight(8),
                   juce::Justification::centredLeft, true);
        synth::ui::paintFocusRing(g, b, *this, 8.0f);
    }

private:
    songsteps::StepKind kind_;
};

ChatEmptyState::ChatEmptyState() {
    entrance_.onFrame = [this] { applyEntrance(); };
    entrance_.jumpTo(1.0f);
    setComponentID("chatEmptyState");
    setTitle("New chat");
    setDescription("Hey, I'm Synthy. Pick a starter or type your own idea.");
    for (int i = 0; i < kStarters; ++i) {
        starters_[(size_t)i] = std::make_unique<Starter>(kSpecs[i]);
        auto& button = *starters_[(size_t)i];
        button.setComponentID("chatStarter" + juce::String(i));
        button.onClick = [this, i] {
            if (onStarter)
                onStarter(kSpecs[i].text);
        };
        addAndMakeVisible(button);
    }
    privacy_.setComponentID("chatPrivacyLine");
    privacy_.setText("Hosted mode sends your prompt and current patch to Agent Synth's servers.",
                     juce::dontSendNotification);
    // The tooltip says the same in full and where to read more.
    privacy_.setTooltip(
        "Hosted mode sends your prompt and current patch to Agent Synth's servers for processing. See " +
        juce::String(synth::branding::kWebsiteUrl) + "/privacy for details.");
    privacy_.setFont(juce::Font(juce::FontOptions(kPrivacyFont)));
    privacy_.setJustificationType(juce::Justification::centred);
    privacy_.setMinimumHorizontalScale(1.0f);
    privacy_.setBorderSize({});
    addChildComponent(privacy_);
}

void ChatEmptyState::setHosted(bool hosted) {
    if (privacy_.isVisible() == hosted)
        return;
    lookAndFeelChanged();
    privacy_.setVisible(hosted);
    resized();
    repaint();
}

void ChatEmptyState::lookAndFeelChanged() {
    privacy_.setColour(juce::Label::textColourId, synth::theme::themeOf(*this).colors.textMuted);
}

int ChatEmptyState::privacyHeight(int width) const {
    return privacy_.isVisible()
               ? AIChatComponent::computeWrappedTextHeight(privacy_.getFont(), privacy_.getText(), width)
               : 0;
}

ChatEmptyState::~ChatEmptyState() = default;

void ChatEmptyState::playEntrance() {
    if (synth::ui::prefersReducedMotion()) {
        entrance_.jumpTo(1.0f);
        return;
    }
    entrance_.jumpTo(0.0f);
    entrance_.fadeTo(1.0f, kEntranceMs, synth::ui::easeOutCubic);
}

void ChatEmptyState::stopEntrance() {
    if (entrance_.isRunning())
        entrance_.jumpTo(1.0f);
}

void ChatEmptyState::applyEntrance() {
    const float shown = entrance_.alpha();
    setAlpha(shown);
    setTransform(juce::AffineTransform::translation(0.0f, (1.0f - shown) * kEntranceRise));
}

juce::Button& ChatEmptyState::starterForTesting(int i) { return *starters_[(size_t)i]; }

std::unique_ptr<juce::AccessibilityHandler> ChatEmptyState::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}

int ChatEmptyState::mascotSizeFor(int height) const {
    const int line = privacyHeight(juce::jmin(getWidth(), 360));
    const int rest = kGreetingHeight + kGap + (line > 0 ? line + kGap : 0) + kStarters * kStarterHeight +
                     (kStarters - 1) * kStarterGap + kGap;
    return juce::jlimit(kMinMascot, kMascotSize, height - rest);
}

float ChatEmptyState::haloStrengthForTesting() const {
    return synth::ui::studioglow::strength(synth::theme::themeOf(*this));
}

void ChatEmptyState::resized() {
    const int w = juce::jmin(getWidth(), 360);
    const int x0 = (getWidth() - w) / 2;
    const int line = privacyHeight(w);
    const int rest = kGreetingHeight + kGap + (line > 0 ? line + kGap : 0) + kStarters * kStarterHeight +
                     (kStarters - 1) * kStarterGap + kGap;
    const int mascot = mascotSizeFor(getHeight());
    // The body line only shows when there is room for it as well.
    const int bodyH = AIChatComponent::computeWrappedTextHeight(juce::Font(juce::FontOptions(kBodyFont)), kBody, w);
    const bool showBody = getHeight() >= mascot + rest + bodyH + kGap;
    // Centred; in a panel too short for all of it the top (mascot, greeting) is what runs off, never the last starter.
    const int total = mascot + rest + (showBody ? bodyH + kGap : 0);
    int y = juce::jmin((getHeight() - total) / 2, getHeight() - total);
    mascot_ = juce::Rectangle<int>(mascot, mascot).withCentre({getWidth() / 2, y + mascot / 2});
    y += mascot + kGap;
    greetingArea_ = {x0, y, w, kGreetingHeight};
    y += kGreetingHeight + kGap;
    bodyArea_ = showBody ? juce::Rectangle<int>(x0, y, w, bodyH) : juce::Rectangle<int>();
    if (showBody)
        y += bodyH + kGap;
    // The privacy line is a disclosure: a short panel drops the body text first, never this.
    if (line > 0) {
        privacy_.setBounds(x0, y, w, line);
        y += line + kGap;
    }
    for (auto& s : starters_) {
        s->setBounds(x0, y, w, kStarterHeight);
        y += kStarterHeight + kStarterGap;
    }
}

void ChatEmptyState::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& c = theme.colors;
    const float glow = synth::ui::studioglow::strength(theme);
    if (glow > 0.0f) {
        const auto centre = mascot_.toFloat().getCentre();
        const float radius = (float)mascot_.getWidth() * 0.95f;
        juce::ColourGradient halo(c.accent.withAlpha(juce::jmin(1.0f, 0.22f * glow)), centre.x, centre.y,
                                  c.accent.withAlpha(0.0f), centre.x + radius, centre.y, true);
        g.setGradientFill(halo);
        g.fillEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
    }
    const auto logo = mascotFor((float)g.getInternalContext().getPhysicalPixelScaleFactor());
    if (logo.isValid()) {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(logo, mascot_.toFloat());
    }
    g.setColour(c.textPrimary);
    g.setFont(synth::theme::AppLookAndFeel::uiSemiBoldFont(kGreetingFont));
    g.drawText(greetingText(), greetingArea_, juce::Justification::centred, false);
    if (!bodyArea_.isEmpty()) {
        g.setColour(c.textMuted);
        g.setFont(juce::Font(juce::FontOptions(kBodyFont)));
        g.drawFittedText(kBody, bodyArea_, juce::Justification::centredTop, 4);
    }
}

} // namespace synth
