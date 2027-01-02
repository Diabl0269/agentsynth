// ToolbarButton.cpp -- the top-bar button's state: its art (rebuilt per theme) and its hover, press and
// lit tweens. Painting lives in AppLookAndFeel::drawToolbarButton (AppLookAndFeelToolbarButton.cpp).
#include "ToolbarButton.h"

#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

namespace {
// Motion timings (docs/layout/animation.md#motion-rules): hover in / out, press, a lit chip filling / emptying.
constexpr double kHoverInMs = 110.0;
constexpr double kHoverOutMs = 90.0;
constexpr double kPressMs = 80.0;
constexpr double kLitInMs = 160.0;
constexpr double kLitOutMs = 110.0;
// The looping glyph fading its keyframes in and out against the rest glyph.
constexpr double kLoopInMs = 140.0;
constexpr double kLoopOutMs = 220.0;
// How far the glyph lifts on hover (px) and how much the chip squashes when pressed.
constexpr float kHoverLiftPx = 1.0f;
constexpr float kPressSquashX = 0.08f;
constexpr float kPressSquashY = 0.14f;
// The lit glyph's soft shapes are ink at this alpha.
constexpr float kLitSoftAlpha = 0.4f;
} // namespace

ToolbarChipSpec toolbarChipSpec(ToolbarButtonLayout layout) {
    switch (layout) {
    case ToolbarButtonLayout::Inline:
        return {30.0f, 24.0f, 7.0f, 19.0f, 11.5f, 1.0f, 6.0f, 4.0f};
    case ToolbarButtonLayout::InlineCompact:
        return {24.0f, 20.0f, 6.0f, 15.0f, 11.5f, 1.0f, 6.0f, 4.0f};
    case ToolbarButtonLayout::InlineStrip:
        return {24.0f, 17.0f, 5.0f, 13.0f, 11.0f, 1.0f, 5.0f, 4.0f};
    case ToolbarButtonLayout::Stacked:
        break;
    }
    return {30.0f, 24.0f, 7.0f, 19.0f, 10.5f, 0.0f, 0.0f, 0.0f};
}

float toolbarChipRingRoom(ToolbarButtonLayout layout) {
    return layout == ToolbarButtonLayout::Stacked ? 0.0f : kChipRingRoom;
}

ToolbarButton::ToolbarButton(const juce::String& name)
    : juce::DrawableButton(name, juce::DrawableButton::ImageAboveTextLabel) {}

ToolbarButton::~ToolbarButton() {
    hover_.driver.stop(updater_);
    press_.driver.stop(updater_);
    lit_.driver.stop(updater_);
    loop_.driver.stop(updater_);
    ring_.driver.stop(updater_);
    wait_.driver.stop(updater_);
    caption_.driver.stop(updater_);
    cycle_.stop(updater_);
}

void ToolbarButton::setLayout(ToolbarButtonLayout layout) {
    if (layout == layout_)
        return;
    layout_ = layout;
    repaint();
}

void ToolbarButton::setContentCentred(bool centred) {
    contentCentred_ = centred;
    repaint();
}

float ToolbarButton::getInlineContentOffset() const {
    if (!contentCentred_ || !isInline() || getButtonText().isEmpty())
        return 0.0f;
    return juce::jmax(0.0f, (float)(getWidth() - getPreferredWidth()) * 0.5f);
}

void ToolbarButton::setLabel(const juce::String& name, bool captionShown) {
    setTitle(name);
    setCaption(captionShown ? name : juce::String());
}

void ToolbarButton::setCaption(const juce::String& caption) {
    setButtonText(caption);
    if (isNeutral())
        slideCaption(caption);
    repaint();
}

int ToolbarButton::getPreferredWidth() const { return getPreferredWidthFor(getButtonText()); }

int ToolbarButton::getPreferredWidthFor(const juce::String& text) const {
    if (isNeutral())
        return neutralWidthFor(text);
    const auto spec = toolbarChipSpec(layout_);
    if (!isInline())
        return (int)std::ceil(spec.chipWidth) + 4;
    if (text.isEmpty())
        return (int)std::ceil(spec.chipWidth) + kChipRingPad;
    const auto font = synth::theme::AppLookAndFeel::uiSemiBoldFont(spec.captionSize);
    const int textWidth = juce::GlyphArrangement::getStringWidthInt(font, text);
    const float room = toolbarChipRingRoom(layout_);
    return (int)std::ceil(spec.inlineLeftInset + spec.chipWidth + spec.inlineGap + spec.inlineRightPad + 2.0f * room) +
           textWidth + 1;
}

void ToolbarButton::setIcon(synth::theme::Icon icon, ToolbarGroup group) {
    icon_ = icon;
    group_ = group;
    motion_ = toolbarIconMotion(icon);
    refreshArt();
}

// Both arts are rebuilt from the icon library's untinted original on every call, so a theme switch
// (applyToolbarIcons, or a look-and-feel change) never recolours an already-recoloured glyph. On a
// lit chip the roles invert: the colour shapes turn ink, soft shapes ink at 40 percent, ink details take the chip's
// fill, and paper details a shade between ink and fill (toolbarLitDetail), so the glyph reads on its filled chip and
// its two tones stay apart.
void ToolbarButton::refreshArt() {
    buildArt();
    repaint();
}

// The rest and lit roles in one list, so a theme whose colours changed in place (the app re-skins its one look and
// feel) is told apart from the one the art was built with.
std::array<juce::Colour, 7> ToolbarButton::artColoursNow() const {
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    if (lf == nullptr)
        return {};
    const auto& theme = lf->getTheme();
    if (isNeutral())
        return {theme.colors.textPrimary, neutralGround(theme),     theme.colors.bg0,   theme.colors.iconInk,
                theme.colors.iconPaper,   getNeutralLitFill(theme), theme.colors.accent};
    return {toolbarGroupHue(theme, group_),
            theme.colors.iconInk,
            theme.colors.iconPaper,
            toolbarLitInk(theme, group_),
            toolbarLitFill(theme, group_),
            toolbarLitDetail(theme, group_),
            theme.colors.accent};
}

void ToolbarButton::buildArt() {
    restArt_ = {};
    litArt_ = {};
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    artLookAndFeel_ = &getLookAndFeel();
    artColours_ = artColoursNow();
    if (lf != nullptr && icon_ != synth::theme::Icon::kCount) {
        if (isNeutral()) {
            buildNeutralArt(*lf);
            return;
        }
        const auto& c = lf->getTheme().colors;
        const auto hue = toolbarGroupHue(lf->getTheme(), group_);
        const synth::theme::IconRoleColours rest{hue, hue.withMultipliedAlpha(synth::theme::kRoleSoftAlpha), c.iconInk,
                                                 c.iconPaper};
        const auto litInk = toolbarLitInk(lf->getTheme(), group_);
        const synth::theme::IconRoleColours lit{litInk, litInk.withMultipliedAlpha(kLitSoftAlpha),
                                                toolbarLitFill(lf->getTheme(), group_),
                                                toolbarLitDetail(lf->getTheme(), group_)};
        restArt_ = splitToolbarIconArt(lf->getRoleIcon(icon_, rest));
        litArt_ = splitToolbarIconArt(lf->getRoleIcon(icon_, lit));
    }
}

// A button given its icon before it has a parent (a constructor) baked the default look and feel's colours: the
// look and feel it resolves only becomes the host's once it is in the hierarchy, and no lookAndFeelChanged follows
// until a later switch. The app also re-skins its one look and feel in place, and a button outside the window then
// (a panel not yet shown, a closed dock) hears nothing of it. Entering the hierarchy or showing rebuilds the art when
// the resolved look and feel, or its theme colours, are not the ones the art was built with; otherwise nothing.
bool ToolbarButton::artIsStale() const {
    return icon_ != synth::theme::Icon::kCount &&
           (artLookAndFeel_ != &getLookAndFeel() || artColours_ != artColoursNow());
}

void ToolbarButton::refreshArtIfLookChanged() {
    if (artIsStale())
        refreshArt();
}

void ToolbarButton::lookAndFeelChanged() {
    juce::DrawableButton::lookAndFeelChanged();
    refreshArt();
}

// Hover, press and lit each follow the button's own state, so a real mouse enter / exit / press and a
// setToggleState() (which JUCE reports through buttonStateChanged) all drive them. Reduce Motion is
// read once when a hover starts.
void ToolbarButton::buttonStateChanged() {
    juce::DrawableButton::buttonStateChanged();
    const bool enabled = isEnabled();
    const float hoverTarget = enabled && getState() != buttonNormal ? 1.0f : 0.0f;
    if (hoverTarget > hover_.target)
        motionEnabled_ = !prefersReducedMotion();
    retarget(hover_, hoverTarget, kHoverInMs, kHoverOutMs);
    retarget(press_, enabled && getState() == buttonDown ? 1.0f : 0.0f, kPressMs, kPressMs);
    retarget(lit_, showsLit() ? 1.0f : 0.0f, kLitInMs, kLitOutMs);
    retarget(wait_, getToggleState() && waiting_ ? 1.0f : 0.0f, kLitInMs, kLitOutMs);
    updateLoop();
}

void ToolbarButton::setWaiting(bool waiting) {
    if (waiting == waiting_)
        return;
    waiting_ = waiting;
    buttonStateChanged();
    repaint();
}

void ToolbarButton::visibilityChanged() {
    juce::DrawableButton::visibilityChanged();
    refreshArtIfLookChanged();
    updateLoop();
}

void ToolbarButton::parentHierarchyChanged() {
    juce::DrawableButton::parentHierarchyChanged();
    refreshArtIfLookChanged();
    updateLoop();
}

void ToolbarButton::setBusy(bool busy) {
    if (busy == busy_)
        return;
    busy_ = busy;
    if (busy)
        motionEnabled_ = !prefersReducedMotion();
    setDescription(busy ? "Assistant is working" : juce::String());
    setHelpText(busy ? "Assistant is working" : juce::String());
    updateLoop();
}

// The loop wants to play while the glyph loops at all and the button is busy or hovered, unless Reduce
// Motion is on. Its keyframes fade in over the rest glyph and out again; the cycle driver runs only
// while some of them show, so an idle button schedules no frames.
void ToolbarButton::updateLoop() {
    const bool wanted = hasLoopingGlyph() && motionEnabled_ && isEnabled() && (busy_ || hover_.target > 0.5f);
    retarget(loop_, wanted ? 1.0f : 0.0f, kLoopInMs, kLoopOutMs);
    if (wanted && isShowing() && !cycle_.isRunning())
        startLoopCycle();
    if (!isLoopActive()) {
        cycle_.stop(updater_);
        loopPhase_ = 0.0f;
    }
}

void ToolbarButton::startLoopCycle() {
    cycle_.start(
        updater_, kToolbarAiCycleMs, [](float t) { return t; },
        [this](float t) {
            loopPhase_ = t;
            repaint();
        },
        [this] {
            loopPhase_ = 0.0f;
            if (isLoopActive() && isShowing())
                startLoopCycle();
        });
}

ToolbarAiFrame ToolbarButton::getLoopFrame() const {
    if (!hasLoopingGlyph())
        return {};
    return toolbarAiBlend(toolbarAiRestFrame(), toolbarAiFrame(loopPhase_), loop_.value);
}

void ToolbarButton::setLoopPhaseForTest(float phase) {
    loopPhase_ = phase;
    repaint();
}

// A retarget runs from the CURRENT value, eases out arriving and in leaving, and lands at once when
// the button is not on screen (no VBlank reaches it: headless tests, a hidden window).
void ToolbarButton::retarget(Fade& fade, float target, double inMs, double outMs) {
    if (target == fade.target)
        return;
    fade.target = target;
    if (!isShowing()) {
        fade.driver.stop(updater_);
        fade.value = target;
        stateFrame();
        return;
    }
    const float from = fade.value;
    const bool arriving = target > from;
    fade.driver.start(
        updater_, arriving ? inMs : outMs, arriving ? easeOutCubic : easeInCubic,
        [this, &fade, from, target](float t) {
            fade.value = from + (target - from) * t;
            stateFrame();
            if (&fade == &caption_ && onWidthChanged)
                onWidthChanged();
        },
        [this, &fade] {
            fade.value = fade.target;
            stateFrame();
            if (&fade == &caption_ && onWidthChanged)
                onWidthChanged();
            if (&fade == &loop_)
                updateLoop(); // the keyframes are gone: stop the cycle
        });
}

juce::AffineTransform ToolbarButton::getPartTransform(int index) const {
    const auto i = (size_t)index;
    if (!motionEnabled_ || isNeutral() || index < 0 || index > 1 || restArt_.parts[i] == nullptr)
        return {};
    return toolbarPartTransform(motion_[i], restArt_.partBounds[i], hover_.value, hover_.target > 0.5f);
}

// A neutral chip changes only its colours on hover and press: in a joined strip a lifted or squashed glyph would shift
// against its dividers.
float ToolbarButton::getIconLift() const { return motionEnabled_ && !isNeutral() ? kHoverLiftPx * hover_.value : 0.0f; }

juce::Point<float> ToolbarButton::getChipSquash() const {
    if (!motionEnabled_ || isNeutral())
        return {1.0f, 1.0f};
    return {1.0f - kPressSquashX * press_.value, 1.0f - kPressSquashY * press_.value};
}

void ToolbarButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) {
    // The art is checked against the theme at paint too, so no path that re-skins without telling this button (one
    // it missed while out of the window) can leave the glyph in another theme's colours. Rebuilt here without a
    // repaint.
    if (artIsStale())
        buildArt();
    if (isNeutral()) {
        // A caption set through setButtonText alone (setLabel slides it) is caught up here.
        if (getButtonText().isNotEmpty() != (caption_.target > 0.5f) ||
            (caption_.target > 0.5f && shownCaption_ != getButtonText()))
            slideCaption(getButtonText());
        syncRing();
    }
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        lf->drawToolbarButton(g, *this, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
    else
        synth::theme::paintToolbarButton(g, *this, synth::theme::themeOf(*this));
}

} // namespace synth::ui
