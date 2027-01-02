// EQHintLine.cpp -- the EQ window's hint line. The curve tells it on every edit, so it only restarts its cross-fade
// when the words differ; a change straight back to the words that are leaving turns the running fade round. Under
// Reduce Motion or Animations Off the new words land at once. Parts that do not fit a narrow window are left out
// whole, never cut: the "All keys" list has them all.

#include "EQHintLine.h"

#include "EQKeyCap.h"
#include "EQKeyList.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/TextLinkButton.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr float kTextPt = 11.0f;
constexpr int kPad = 4;
constexpr int kLeadGap = 10;
constexpr int kSeparatorWidth = 14;
constexpr int kCapGap = 4;

// An off band can still hold the selection (the keys switch it back on), but it has no dot to drag, so the line
// speaks only for the selected bands that are on.
EqHint hintFor(const EQCurveComponent& curve) {
    std::vector<int> shown;
    for (const int band : curve.getSelectedBands())
        if (curve.getBands()[(size_t)band].enabled)
            shown.push_back(band);
    const int cursor = curve.getSelectedBand();
    const bool cursorShown = std::find(shown.begin(), shown.end(), cursor) != shown.end();
    return makeEqHint(shown, cursorShown || shown.empty() ? cursor : shown.front(), curve.getShortcutManager());
}

int textWidth(const juce::Font& font, const juce::String& text) {
    return juce::roundToInt(std::ceil(juce::GlyphArrangement::getStringWidth(font, text))) + 1;
}
} // namespace

EQHintLine::EQHintLine(EQCurveComponent& curve)
    : curve_(curve)
    , link_(std::make_unique<TextLinkButton>("All keys", juce::Justification::centred, TextLinkRole::Secondary))
    , keyList_(std::make_unique<PopoverSlot>()) {
    setComponentID("eqWindowHint");
    setInterceptsMouseClicks(false, true);
    link_->setComponentID("eqWindowAllKeys");
    link_->setDescription("Opens every mouse gesture and key of the EQ curve");
    link_->setTooltip("Show every EQ key and mouse gesture");
    link_->onClick = [this] { openKeyList(); }; // Return presses it; Space stays the app's play/stop
    addAndMakeVisible(*link_);
    curve_.addListener(this);
    shown_ = hintFor(curve_);
    setTitle(shown_.spoken());
}

EQHintLine::~EQHintLine() {
    curve_.removeListener(this);
    if (watched_ != nullptr)
        watched_->removeChangeListener(this);
    if (auto* box = keyList_->box())
        box->removeKeyListener(this);
    keyList_->close(); // the list leaves with its fade, not with the window's pop
}

void EQHintLine::followShortcuts() {
    if (watched_ != nullptr)
        watched_->removeChangeListener(this);
    // Listening changes nothing in the table, so the curve's read-only pointer is enough.
    watched_ = const_cast<ShortcutManager*>(curve_.getShortcutManager());
    if (watched_ != nullptr)
        watched_->addChangeListener(this);
    eqCurveChanged();
}

void EQHintLine::changeListenerCallback(juce::ChangeBroadcaster*) { eqCurveChanged(); }

void EQHintLine::eqCurveChanged() {
    if (!(said_ == EqHint())) {
        show(said_);
        return;
    }
    if (notice_.isEmpty()) {
        show(hintFor(curve_));
        return;
    }
    EqHint noticed;
    noticed.parts.push_back({{}, notice_});
    show(std::move(noticed));
}

void EQHintLine::say(EqHint hint) {
    said_ = std::move(hint);
    eqCurveChanged();
}

void EQHintLine::setNotice(const juce::String& notice) {
    notice_ = notice;
    eqCurveChanged();
}

void EQHintLine::show(EqHint next) {
    if (next == shown_)
        return;
    const bool turningBack = fade_.isRunning() && next == leaving_;
    const float from = turningBack ? 1.0f - progress_ : 0.0f;
    leaving_ = std::move(shown_);
    shown_ = std::move(next);
    setTitle(shown_.spoken());
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    repaint();

    fade_.stop(vblank_);
    const double ms = motionMs(kFadeMs, 0.0);
    if (ms <= 0.0 || (!forceAnimate_ && !isShowing())) {
        progress_ = 1.0f;
        return;
    }
    progress_ = from;
    fade_.start(
        vblank_, ms, [](float t) { return t; },
        [this, from](float t) {
            progress_ = from + (1.0f - from) * t;
            repaint();
        },
        [this] {
            progress_ = 1.0f;
            repaint();
        });
}

void EQHintLine::openKeyList() {
    PopoverOptions options;
    options.trigger = link_.get();
    const float scale = getTransform().mat00; // the list reads as large as this line does
    const auto result =
        keyList_->open([this, scale] { return std::make_unique<EQKeyList>(curve_.getShortcutManager(), scale); },
                       link_->getScreenBounds(), nullptr, options);
    if (result == PopoverSlot::Result::Opened && keyList_->box() != nullptr)
        keyList_->box()->addKeyListener(this);
}

// The list is a window of its own: undo, redo and play still reach the app through the EQ window. Escape is the
// list's own (the box closes it), so it never also closes the EQ window.
bool EQHintLine::keyPressed(const juce::KeyPress& key, juce::Component*) {
    if (key.isKeyCode(juce::KeyPress::escapeKey))
        return false;
    auto* window = getParentComponent();
    return window != nullptr && window->keyPressed(key);
}

int EQHintLine::linkWidth() const { return static_cast<const TextLinkButton&>(*link_).getIdealWidth(); }

void EQHintLine::resized() { link_->setBounds(getLocalBounds().removeFromRight(linkWidth())); }

void EQHintLine::paint(juce::Graphics& g) {
    if (progress_ < 1.0f)
        paintHint(g, leaving_, 1.0f - progress_);
    paintHint(g, shown_, progress_);
}

void EQHintLine::paintHint(juce::Graphics& g, const EqHint& hint, float alpha) const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    auto area = getLocalBounds();
    area.removeFromRight(linkWidth() + kPad);
    area.removeFromLeft(kPad);
    const juce::Font font(kTextPt);
    const juce::Font bold(kTextPt, juce::Font::bold);
    juce::Graphics::ScopedSaveState state(g);
    g.beginTransparencyLayer(alpha);
    if (hint.lead.isNotEmpty()) {
        g.setFont(bold);
        g.setColour(colors.textPrimary);
        g.drawText(hint.lead, area.removeFromLeft(textWidth(bold, hint.lead)), juce::Justification::centredLeft, false);
        area.removeFromLeft(kLeadGap);
    }
    bool first = true;
    for (const auto& part : hint.parts) {
        const int capWidth = part.key.isEmpty() ? 0 : eqKeyCapWidth(part.key) + kCapGap;
        const int words = textWidth(font, part.text);
        if (capWidth + words + (first ? 0 : kSeparatorWidth) > area.getWidth())
            break;
        g.setFont(font);
        g.setColour(colors.textMuted);
        if (!first)
            g.drawText(juce::String(juce::CharPointer_UTF8("\xc2\xb7")), area.removeFromLeft(kSeparatorWidth),
                       juce::Justification::centred, false);
        first = false;
        if (capWidth > 0) {
            paintEqKeyCap(g, area.removeFromLeft(capWidth - kCapGap).toFloat(), part.key, colors);
            area.removeFromLeft(kCapGap);
        }
        g.setFont(font);
        g.setColour(colors.textMuted);
        g.drawText(part.text, area.removeFromLeft(words), juce::Justification::centredLeft, false);
    }
    g.endTransparencyLayer();
}

std::unique_ptr<juce::AccessibilityHandler> EQHintLine::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
}

} // namespace synth::ui
