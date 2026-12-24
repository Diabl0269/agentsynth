#include "AppLookAndFeel.h"
#include "TickToggleMetrics.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/IconButton.h"
#include "UI/Theme/IconGlyphs.h"
#include "UI/Theme/IconTileDepth.h"
#include "UI/Theme/ReadableText.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.h"
#include "UI/Timeline/FollowPlayheadButton.h"
#include "UI/Timeline/TrackColour.h"

namespace synth::theme {

using synth::ui::ButtonStateEase;

// Concern: text buttons, drawable (toolbar) buttons, icon buttons, and toggle buttons.

// The fill while the button shows its ring: a fill that would swallow the ring steps in from its outer edges (not from
// an edge it is joined to a neighbour on), so the surface shows as a band between fill and ring.
namespace {
juce::Rectangle<float> steppedInFill(const juce::Button& button, juce::Rectangle<float> bounds, juce::Colour fill,
                                     const Theme& theme) {
    if (!synth::ui::fillHidesFocusRing(fill, theme))
        return bounds;
    const float inset = synth::ui::focusFillInset(button, theme);
    if (inset <= 0.0f)
        return bounds;
    const int edges = button.getConnectedEdgeFlags();
    const float left = (edges & juce::Button::ConnectedOnLeft) != 0 ? 0.0f : inset;
    const float right = (edges & juce::Button::ConnectedOnRight) != 0 ? 0.0f : inset;
    // A short button keeps its label on the fill: the step-in from the top and bottom leaves the text's own height.
    const float textHeight = (float)juce::jmin(15, button.getHeight() - 6);
    const float vertical = juce::jmin(inset, juce::jmax(0.0f, ((float)button.getHeight() - textHeight) * 0.5f));
    const float top = (edges & juce::Button::ConnectedOnTop) != 0 ? 0.0f : vertical;
    const float bottom = (edges & juce::Button::ConnectedOnBottom) != 0 ? 0.0f : vertical;
    return bounds.withTrimmedLeft(juce::jmax(0.0f, left - bounds.getX()))
        .withTrimmedRight(juce::jmax(0.0f, right - ((float)button.getWidth() - bounds.getRight())))
        .withTrimmedTop(juce::jmax(0.0f, top - bounds.getY()))
        .withTrimmedBottom(juce::jmax(0.0f, bottom - ((float)button.getHeight() - bounds.getBottom())));
}
} // namespace

namespace {
// The ringed state (ButtonStateEase::kRingProperty): a 2 px edge in the lit colour over the border, the middle left
// empty, so "held by something else" reads apart from both lit and a disabled control. A lit fill eases in over it.
void paintStateRing(juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour ink, float radius) {
    if (ink.getAlpha() == 0)
        return;
    constexpr float kRingWidth = 2.0f;
    g.setColour(ink);
    g.drawRoundedRectangle(bounds.reduced(kRingWidth * 0.5f - 0.5f), juce::jmax(0.0f, radius - kRingWidth * 0.5f),
                           kRingWidth);
}
} // namespace

void AppLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                                          bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) {
    const auto& c = theme.colors;
    const auto& m = theme.metrics;

    auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);

    // Hover, press and toggled-on ease (ButtonStateEase). The off/on fills come from the button's own colours when
    // `backgroundColour` is one of them (a plain TextButton); a caller that passes its own colour keeps it.
    const auto offFill = button.findColour(juce::TextButton::buttonColourId);
    const auto onFill = button.findColour(juce::TextButton::buttonOnColourId);
    if (static_cast<bool>(button.getProperties()[kStripSegmentProperty])) {
        ButtonStateEase::update(button, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
        return; // the strip owns the fill, the border and the ring
    }
    const bool ownsFill = backgroundColour == (button.getToggleState() ? onFill : offFill);
    const auto amounts = ButtonStateEase::update(button, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
    const juce::Colour fill = ButtonStateEase::blend(amounts, [&](bool on, bool hot, bool down) {
        const auto base = ownsFill ? (on ? onFill : offFill) : backgroundColour;
        return down ? base.darker(0.2f) : (hot ? base.brighter(0.12f) : base);
    });

    const float dim = button.isEnabled() && paintsDimmed(button) ? kDisabledControlAlpha
                                                                 : 1.0f - (1.0f - kDisabledControlAlpha) * amounts.off;
    g.setColour(fill.withMultipliedAlpha(dim));
    // A fill stepped in from the ring keeps the ring's curve: its corner radius shrinks by how far it stands in, so the
    // band between the two is even all round (the same centre for both curves).
    const auto fillArea = steppedInFill(button, bounds, fill, theme);
    const float stepIn = juce::jmax(fillArea.getX() - bounds.getX(), fillArea.getY() - bounds.getY());
    const float edgeToFill = stepIn > 0.0f ? stepIn + 0.5f : 0.0f; // bounds already stands 0.5 px in from the button
    g.fillRoundedRectangle(fillArea, juce::jmax(0.0f, m.pillRadius - edgeToFill));

    // A juce::TextButton needs its own keyboard-focus indicator: LookAndFeel_V4's default draws
    // none, and Button::paint() only ever passes this function isOver()/isDown()
    // (juce_Button.cpp), never focus state. Reuses drawTextEditorOutline/drawComboBox's own
    // "accent outline when focused, same border weight" convention rather than inventing a new
    // style, so every plain TextButton in the app shows focus. The focused ring is the shared one
    // (thicker on a light theme, where a 1 px accent line beside the grey border read as no ring).
    if (auto* pen = dynamic_cast<const synth::ui::DrawPenButton*>(&button))
        pen->paintMarkUnderBorder(g);

    // A button may name its own border (juce's usual outline id): a filled chip needs one that stands off the page.
    const auto border = button.isColourSpecified(juce::ComboBox::outlineColourId)
                            ? button.findColour(juce::ComboBox::outlineColourId)
                            : c.border;
    g.setColour(border.withMultipliedAlpha(dim));
    g.drawRoundedRectangle(bounds, m.pillRadius, m.borderWidth);
    paintStateRing(g, bounds, onFill.withMultipliedAlpha(dim * amounts.ring), m.pillRadius);
    synth::ui::paintFocusRing(g, button.getLocalBounds().toFloat(), button, m.pillRadius);
}

juce::Font AppLookAndFeel::getTextButtonFont(juce::TextButton& button, int buttonHeight) {
    // A button that pads its content (the dock tab, whose ring sits on its edge) keeps the label size of its rows.
    if (const auto& fixed = button.getProperties()[kTextFontHeightProperty]; !fixed.isVoid())
        return juce::Font(juce::FontOptions((float)fixed));
    return juce::Font(juce::FontOptions((float)juce::jmin(15, buttonHeight - 6)));
}

void AppLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button, bool /*shouldDrawButtonAsHighlighted*/,
                                    bool /*shouldDrawButtonAsDown*/) {
    g.setFont(getTextButtonFont(button, button.getHeight()));
    g.setColour(textButtonInk(button));
    g.drawFittedText(button.getButtonText(), textButtonLabelArea(button), juce::Justification::centred, 1);
}

juce::Colour AppLookAndFeel::textButtonInk(const juce::TextButton& button) {
    const auto textOff = button.findColour(juce::TextButton::textColourOffId);
    const auto textOn = button.findColour(juce::TextButton::textColourOnId);
    // A ringed button's label takes the ring's colour, as the lit one takes the lit ink.
    const auto amounts = ButtonStateEase::current(button);
    const float alpha = button.isEnabled() && paintsDimmed(button) ? kDisabledControlAlpha : 1.0f - 0.5f * amounts.off;
    const auto restInk =
        ButtonStateEase::mix(textOff, button.findColour(juce::TextButton::buttonOnColourId), amounts.ring);
    return ButtonStateEase::mix(restInk, textOn, amounts.on).withMultipliedAlpha(alpha);
}

juce::Rectangle<int> AppLookAndFeel::textButtonLabelArea(const juce::TextButton& button) {
    return textButtonLabelArea(button, button.getWidth());
}

juce::Rectangle<int> AppLookAndFeel::textButtonLabelArea(const juce::TextButton& button, int width) {
    // A negative inset gives back some of the 4 px each side (a segment too narrow to spare them).
    const int left = 4 + static_cast<int>(button.getProperties()[kTextInsetLeftProperty]);
    const int right = 4 + static_cast<int>(button.getProperties()[kTextInsetRightProperty]);
    return {left, 0, juce::jmax(0, width - left - right), button.getHeight()};
}

void AppLookAndFeel::drawDrawableButton(juce::Graphics& g, juce::DrawableButton& button,
                                        bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) {
    // LookAndFeel_V2::drawDrawableButton (the base every V4 build still falls through to) paints
    // its background with an unconditional g.fillAll() keyed only on toggle state - no hover/press
    // distinction and no rounding - so it cannot host the themed pill this component needs. We
    // fully own the background+label paint here instead. The icon itself is a CHILD Drawable
    // positioned by DrawableButton::resized()/getImageBounds() and painted separately — its
    // rest/hover/toggled-on tint comes from the pre-tinted Drawable variants the owner hands to
    // setImages() (MixerIconButton: muted/textPrimary/accent, mirroring the label ladder below), not
    // from anything painted in here. The top bar's buttons are ToolbarButtons, painted by
    // drawToolbarButton instead.
    // A card header's icon button is the shared chip, the same as Show Scope (CardChipPaint.h).
    if (button.getProperties()[synth::ui::kCardChipProperty]) {
        synth::ui::paintCardChipButton(g, button, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
        return;
    }
    const auto& c = theme.colors;
    const auto& m = theme.metrics;

    const bool isEnabled = button.isEnabled();
    const bool isHot = shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown; // hover OR press
    // A resting chip (the timeline's Follow button) is the Snap chip's size and rows, outlined at rest: the one border
    // is its own, so nothing is painted behind it by a parent and no pixel falls outside its shape.
    const bool restingChip = dynamic_cast<const synth::ui::FollowPlayheadButton*>(&button) != nullptr;
    const auto bounds = restingChip ? toolbarIconChipIn(button.getLocalBounds().toFloat()).reduced(0.5f)
                                    : button.getLocalBounds().toFloat().reduced(1.0f);
    const float radius =
        restingChip ? synth::ui::toolbarChipSpec(synth::ui::ToolbarButtonLayout::Inline).chipRadius : m.pillRadius;

    // Background pill. Disabled never fills. Toggled-on reads as "active", not as a big filled
    // button: a light ~13-15% accent wash, with hover/press only nudging it a couple of points
    // stronger — never the heavy ~0.22-0.30-alpha fill this replaced. Off-state hover/press get a
    // soft neutral surface wash instead.
    // Hover, press and toggled-on ease (ButtonStateEase); the rungs below are what each state settles to.
    const auto amounts = ButtonStateEase::update(button, isEnabled && isHot, isEnabled && shouldDrawButtonAsDown);
    const juce::Colour fill = ButtonStateEase::blend(amounts, [&](bool on, bool hot, bool down) {
        if (!isEnabled)
            return juce::Colours::transparentBlack;
        // A resting chip lit is the button's solid on colour (the glyph turns to the dark icon ink on it), as it always
        // was.
        if (on)
            return restingChip ? button.findColour(juce::TextButton::buttonOnColourId)
                               : c.accent.withAlpha(down ? 0.20f : (hot ? 0.15f : 0.13f));
        if (down)
            return c.surfaceHi.withAlpha(0.85f);
        return hot ? c.surface.withAlpha(0.6f) : juce::Colours::transparentBlack;
    });

    if (restingChip && isEnabled) {
        g.setColour(c.border.withAlpha(0.35f));
        g.fillRoundedRectangle(bounds, radius);
    }
    if (!fill.isTransparent()) {
        g.setColour(fill);
        g.fillRoundedRectangle(bounds, radius);
    }
    if (restingChip) {
        g.setColour(c.border.withAlpha(isEnabled ? 0.7f : 0.35f));
        g.drawRoundedRectangle(bounds, radius, m.borderWidth);
    }

    // A hairline accent stroke at low alpha reinforces "toggled on" without outlining the whole
    // pill heavily (the old 0.6-alpha ring read as a button, not a state). It fades with the toggle.
    if (isEnabled && amounts.on > 0.0f && !restingChip) {
        g.setColour(c.accent.withAlpha(0.35f * amounts.on));
        g.drawRoundedRectangle(bounds, radius, m.borderWidth);
    }

    // Label colour follows the same rest -> hover -> toggled-on ladder as the icon Drawable
    // variants: muted at rest, textPrimary on hover/press, full accent when toggled on, textDisabled
    // when disabled. Computed here from theme tokens directly rather than read off the stock
    // DrawableButton::textColourId/textColourOnId ColourIds (those stay themed in applyTheme()
    // only as a fallback for any stock JUCE draw path that bypasses this LookAndFeel).
    const juce::Colour textColour = ButtonStateEase::blend(amounts, [&](bool on, bool hot, bool) {
        if (!isEnabled)
            return c.textDisabled;
        return on ? c.accent : (hot ? c.textPrimary : c.textMuted);
    });

    // Label geometry: a fixed, readable size docked to the bottom of the strip with a small gap
    // above it — NOT LookAndFeel_V2's cropped-to-16px-then-25%-of-height formula, which is what
    // produced unreadable ~7-9px text at the toolbar's old 36px height.
    if (button.getStyle() == juce::DrawableButton::ImageAboveTextLabel && button.getButtonText().isNotEmpty()) {
        static constexpr float kLabelSize = 11.0f;
        static constexpr float kLabelBottomPad = 6.0f; // balances the ~8px top inset an icon gets from
                                                       // its edgeIndent, so the icon+label block reads
                                                       // centred, not top-heavy.
        static constexpr float kLabelSideInset = 4.0f;

        const auto full = button.getLocalBounds().toFloat();
        const juce::Rectangle<float> textArea(kLabelSideInset, full.getBottom() - kLabelSize - kLabelBottomPad,
                                              juce::jmax(0.0f, full.getWidth() - 2.0f * kLabelSideInset), kLabelSize);

        g.setFont(juce::Font(kLabelSize));
        g.setColour(textColour);
        g.drawFittedText(button.getButtonText(), textArea.toNearestInt(), juce::Justification::centred, 1);
    }

    if (restingChip) {
        // The Snap chip's ring: the button's box less 1 px, at the chip's corner less the ring's stroke.
        synth::ui::paintFocusRing(g, button.getLocalBounds().toFloat().reduced(1.0f), button,
                                  juce::jmax(0.0f, radius - synth::ui::focusRingThickness(theme)));
        return;
    }
    synth::ui::paintFocusRing(g, bounds, button, m.pillRadius);
}

// ---- the one icon button ---------------------------------------------------------------------
namespace {
// The wash behind an engaged button that has an on-colour (the record button), so "armed" reads from
// across the room and not only from the small glyph.
constexpr float kOnWashAlpha = 0.18f;
constexpr float kBareHoverAlpha = 0.08f;
constexpr float kBarePressAlpha = 0.14f;
constexpr float kBareOnAlpha = 0.13f; // the same lit wash drawDrawableButton gives a toggled-on button
constexpr float kBareOnHoverAlpha = 0.15f;
constexpr float kBareOnPressAlpha = 0.20f;
constexpr float kRoundHoverAlpha = 0.18f;
constexpr float kRoundPressAlpha = 0.28f;
constexpr float kDangerHoverAlpha = 0.15f;
constexpr float kDangerPressAlpha = 0.28f;
constexpr float kFramedHoverBrighten = 0.15f;
} // namespace

namespace {
using IconStyle = synth::ui::IconButton::Style;

// The glyph colour of each settled state: disabled, lit (the on-colour or accent), hot, then rest.
juce::Colour themedGlyphColour(const Theme& theme, const synth::ui::IconButton& button, bool on, bool hot) {
    const auto& c = theme.colors;
    if (!button.isEnabled())
        return c.textDisabled;
    if (on)
        return button.getOnTone() == synth::ui::IconButton::OnTone::Plain ? c.textPrimary
                                                                          : button.getOnColour().value_or(c.accent);
    if (hot)
        return button.getStyle() == IconStyle::Danger ? c.error : c.textPrimary;
    return c.textMuted;
}

// An icon on a toggled-on text button (the swap and detach icons on the active dock tab) sits on that button's on
// fill, which is the accent: the glyph keeps its colour only where that reads there, else white or black.
juce::Colour glyphColourFor(const Theme& theme, const synth::ui::IconButton& button, bool on, bool hot) {
    const auto glyph = themedGlyphColour(theme, button, on, hot);
    const auto* tab = dynamic_cast<const juce::TextButton*>(button.getParentComponent());
    if (tab == nullptr || !tab->getToggleState() || !button.isEnabled())
        return glyph;
    return readableTextOn(tab->findColour(juce::TextButton::buttonOnColourId), glyph);
}

// Each background layer is a colour per settled state, so hover, press and toggled-on ease (ButtonStateEase).
juce::Colour framedFill(const Theme& theme, bool hot) {
    return hot ? theme.colors.surface.brighter(kFramedHoverBrighten) : theme.colors.surface;
}

juce::Colour framedWash(const synth::ui::IconButton& button, bool on) {
    const bool engaged = on && button.getOnColour().has_value();
    return engaged ? button.getOnColour()->withAlpha(kOnWashAlpha) : juce::Colours::transparentBlack;
}

juce::Colour framedBorder(const Theme& theme, const synth::ui::IconButton& button, bool on) {
    return on && button.getOnColour().has_value() ? *button.getOnColour() : theme.colors.border;
}

// The hover/press wash of the Bare, Round and Danger styles (transparent at rest).
juce::Colour washColour(const Theme& theme, const synth::ui::IconButton& button, bool on, bool hot, bool down) {
    const auto& c = theme.colors;
    switch (button.getStyle()) {
    case IconStyle::Bare:
        // Toggled on (with the accent tone) reads like a lit toolbar toggle: a light accent wash.
        if (button.isEnabled() && on && button.getOnTone() == synth::ui::IconButton::OnTone::Accent &&
            !button.getOnColour().has_value())
            return c.accent.withAlpha(down ? kBareOnPressAlpha : (hot ? kBareOnHoverAlpha : kBareOnAlpha));
        return hot ? c.textPrimary.withAlpha(down ? kBarePressAlpha : kBareHoverAlpha)
                   : juce::Colours::transparentBlack;
    case IconStyle::Round:
        return hot ? c.accent.withAlpha(down ? kRoundPressAlpha : kRoundHoverAlpha) : juce::Colours::transparentBlack;
    case IconStyle::Danger:
        return hot ? c.error.withAlpha(down ? kDangerPressAlpha : kDangerHoverAlpha) : juce::Colours::transparentBlack;
    case IconStyle::Framed:
    case IconStyle::Pill: // painted by paintGlyphPill
        break;
    }
    return juce::Colours::transparentBlack;
}

void paintIconButtonBackground(juce::Graphics& g, const synth::ui::IconButton& button, const Theme& theme,
                               const ButtonStateEase::Amounts& amounts) {
    const float radius = theme.metrics.cornerRadiusSmall;
    const auto full = button.getLocalBounds().toFloat();

    if (button.getStyle() == IconStyle::Framed) {
        const auto bounds = full.reduced(1.0f);
        // The Rich tile layers (shared with the top bar's chips): a lit toggle glows in its on-colour, an idle tile
        // takes a neutral light. No-ops at Soft and Flat.
        const auto tileHue = button.getOnColour()
                                 .value_or(theme.colors.accent)
                                 .interpolatedWith(theme.colors.textMuted, 1.0f - amounts.on);
        paintIconTileUnder(g, bounds, radius, tileHue, amounts.on, theme);
        g.setColour(ButtonStateEase::blend(amounts, [&](bool, bool hot, bool) { return framedFill(theme, hot); }));
        g.fillRoundedRectangle(bounds, radius);
        const auto wash = ButtonStateEase::blend(amounts, [&](bool on, bool, bool) { return framedWash(button, on); });
        if (!wash.isTransparent()) {
            g.setColour(wash);
            g.fillRoundedRectangle(bounds, radius);
        }
        button.paintUnderBorder(g, bounds, radius);
        g.setColour(
            ButtonStateEase::blend(amounts, [&](bool on, bool, bool) { return framedBorder(theme, button, on); }));
        g.drawRoundedRectangle(bounds, radius, theme.metrics.borderWidth);
        paintIconTileOver(g, bounds, radius, tileHue, amounts.on, 1.0f - amounts.on, theme);
        return;
    }
    const auto wash = ButtonStateEase::blend(
        amounts, [&](bool on, bool hot, bool down) { return washColour(theme, button, on, hot, down); });
    // A toggled-on tool (accent Bare) is the one non-framed tile that lights up: at Rich it glows like a lit chip.
    const bool litTool = button.getStyle() == IconStyle::Bare && button.isEnabled() && amounts.on > 0.0f &&
                         button.getOnTone() == synth::ui::IconButton::OnTone::Accent &&
                         !button.getOnColour().has_value();
    if (litTool)
        paintIconTileUnder(g, full, radius, theme.colors.accent, amounts.on, theme);
    if (!wash.isTransparent()) {
        g.setColour(wash);
        if (button.getStyle() == IconStyle::Round)
            g.fillEllipse(full);
        else
            g.fillRoundedRectangle(full, radius);
    }
    if (litTool)
        paintIconTileOver(g, full, radius, theme.colors.accent, amounts.on, 0.0f, theme);
}
} // namespace

juce::Colour iconButtonGlyphColour(const Theme& theme, const synth::ui::IconButton& button, bool highlighted,
                                   bool down) {
    return glyphColourFor(theme, button, button.getToggleState(), highlighted || down);
}

void paintIconButton(juce::Graphics& g, const synth::ui::IconButton& button, const Theme& theme, bool highlighted,
                     bool down) {
    using Style = synth::ui::IconButton::Style;
    const bool hot = button.isEnabled() && (highlighted || down);
    const auto amounts = ButtonStateEase::update(button, hot, button.isEnabled() && down);
    paintIconButtonBackground(g, button, theme, amounts);

    const auto full = button.getLocalBounds().toFloat();
    const auto glyphArea = button.getStyle() == Style::Framed ? full.reduced(1.0f) : full;
    synth::theme::paintGlyph(
        g, button.currentGlyph(), glyphArea,
        ButtonStateEase::blend(amounts, [&](bool on, bool h, bool) { return glyphColourFor(theme, button, on, h); }));

    // juce::Button::paint() hands paintButton() only isOver()/isDown(), never focus state, so the
    // ring is drawn here; Button repaints on focus changes itself.
    const bool round = button.getStyle() == Style::Round;
    const float ringRadius = round ? full.getWidth() * 0.5f : theme.metrics.cornerRadiusSmall;
    (button.forceFocusRingForTest ? synth::ui::paintFocusRingAlways : synth::ui::paintFocusRing)(g, full, button,
                                                                                                 ringRadius);
}

void AppLookAndFeel::drawIconButton(juce::Graphics& g, synth::ui::IconButton& button,
                                    bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) {
    paintIconButton(g, button, theme, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
}

void AppLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool shouldDrawButtonAsHighlighted,
                                      bool /*shouldDrawButtonAsDown*/) {
    paintToggleButton(g, button, shouldDrawButtonAsHighlighted,
                      button.hasKeyboardFocus(false) && synth::ui::focusMarksShown());
}

void AppLookAndFeel::paintToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                       bool shouldDrawButtonAsHighlighted, bool keyboardFocused) {
    if (button.getProperties()[kTogglePillProperty]) {
        paintTogglePill(g, button, shouldDrawButtonAsHighlighted, keyboardFocused);
        return;
    }
    // A disabled or dimmed toggle paints whole at reduced alpha; a dimmed one (still focusable) keeps
    // its focus ring at full strength, outside the layer.
    const bool dimmed = paintsDimmed(button);
    const auto paintMark = (bool)button.getProperties()[synth::ui::kSwitchToggleProperty]
                               ? &AppLookAndFeel::paintSwitchToggle
                               : &AppLookAndFeel::paintTickToggle;
    if (dimmed)
        g.beginTransparencyLayer(kDisabledControlAlpha);
    (this->*paintMark)(g, button, shouldDrawButtonAsHighlighted, keyboardFocused && !dimmed, false);
    if (dimmed) {
        g.endTransparencyLayer();
        if (keyboardFocused)
            (this->*paintMark)(g, button, false, true, /*focusRingOnly*/ true);
    }
}

bool AppLookAndFeel::paintsDimmed(const juce::Component& component) {
    if (!component.isEnabled() || (bool)component.getProperties()[kDimmedProperty])
        return true;
    const auto* parent = component.getParentComponent();
    return parent != nullptr && (bool)parent->getProperties()[kDimmedProperty];
}

int AppLookAndFeel::togglePillWidth(const juce::String& text) {
    constexpr int kSidePadding = 10;
    return uiTextWidth(text, kTogglePillFontHeight) + 2 * kSidePadding;
}

namespace {
constexpr float kPillGlyphSize = 13.0f;
constexpr float kPillChipRadius = 5.0f; // the corner of a timeline row's chips
} // namespace

// The footer row's small toggle: a rounded pill, filled with the tick colour when on (text in the
// background colour), an outlined surface when off; the accent focus ring hugs the pill (a lit pill steps in from it).
void AppLookAndFeel::paintTogglePill(juce::Graphics& g, juce::ToggleButton& button, bool shouldDrawButtonAsHighlighted,
                                     bool keyboardFocused) {
    const auto& c = theme.colors;
    const bool disabled = paintsDimmed(button);
    if (disabled)
        g.beginTransparencyLayer(kDisabledControlAlpha);

    const auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);
    const bool chip = button.getProperties()[kPillChipProperty];
    const float radius = chip ? kPillChipRadius : bounds.getHeight() * 0.5f;
    const auto offFill = chip ? c.bg1 : c.surface;
    // Toggled-on and hover ease (ButtonStateEase).
    const auto amounts = ButtonStateEase::update(button, shouldDrawButtonAsHighlighted, false);
    const auto tick = button.findColour(juce::ToggleButton::tickColourId);
    // The off outline reaches the 3:1 border floor on the surface and the window background, like a chip's border.
    const auto restOutline = synth::theme::nudgeToContrast(button.findColour(juce::ToggleButton::tickDisabledColourId),
                                                           {c.surface, c.bg0}, 3.0);
    const auto outline = chip ? ButtonStateEase::mix(restOutline, c.accent, amounts.hover) : restOutline;
    const auto textOff = button.findColour(juce::ToggleButton::textColourId);
    // The lit pill is the accent to its edge, which would swallow the ring: while the ring shows, the fill and its rim
    // step in from it (focusSteppedFill), so the surface shows as a band between them.
    // Between mixed and on the two amounts swap places; their sum keeps the half already lit from dimming on the way.
    const float filled = juce::jmin(1.0f, amounts.on + amounts.mixed);
    const auto body = synth::ui::focusSteppedFill(button, theme, bounds, bounds, filled);
    const float bodyRadius = chip ? radius * body.getHeight() / bounds.getHeight() : body.getHeight() * 0.5f;
    g.setColour(ButtonStateEase::mix(offFill, tick, amounts.on));
    g.fillRoundedRectangle(body, bodyRadius);
    // Mixed: the fill covers the left half only, the same half-filled mark a macro card's mixed bypass and mute use.
    const auto leftHalf = body.withWidth(body.getWidth() * 0.5f).getSmallestIntegerContainer();
    if (amounts.mixed > 0.0f) {
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(leftHalf.withRight((int)body.getCentreX()));
        g.setColour(ButtonStateEase::mix(offFill, tick, filled));
        g.fillRoundedRectangle(body, bodyRadius);
    }
    g.setColour(ButtonStateEase::mix(outline, tick, filled));
    g.drawRoundedRectangle(body, bodyRadius, theme.metrics.borderWidth);

    const float textAlpha = juce::jmax(0.9f + 0.1f * amounts.hover, 0.9f + 0.1f * filled);
    const auto textColour = ButtonStateEase::mix(textOff, c.bg0, amounts.on).withMultipliedAlpha(textAlpha);
    g.setColour(textColour);
    g.setFont(uiFont(kTogglePillFontHeight));
    const auto offWord = button.getProperties()[kPillOffWordProperty].toString();
    if (const auto* glyph = button.getProperties().getVarPointer(kPillGlyphProperty);
        glyph != nullptr && button.getButtonText().isNotEmpty()) {
        synth::theme::paintGlyph(
            g, static_cast<Glyph>((int)*glyph),
            button.getLocalBounds().toFloat().withSizeKeepingCentre(kPillGlyphSize, kPillGlyphSize),
            ButtonStateEase::mix(textOff, c.iconInk, amounts.on).withMultipliedAlpha(textAlpha));
    } else if (offWord.isEmpty()) {
        g.drawFittedText(button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, 1);
    } else { // never a blank pill: one word fades out as the other fades in
        g.setColour(textColour.withMultipliedAlpha(1.0f - amounts.on));
        g.drawFittedText(offWord, button.getLocalBounds(), juce::Justification::centred, 1);
        g.setColour(textColour.withMultipliedAlpha(amounts.on));
        g.drawFittedText(button.getProperties()[kPillOnWordProperty].toString(), button.getLocalBounds(),
                         juce::Justification::centred, 1);
    }
    if (amounts.mixed > 0.0f) { // the letters on the filled half read in the lit pill's ink
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(leftHalf.withRight((int)body.getCentreX()));
        g.setColour(ButtonStateEase::mix(textOff, c.bg0, filled).withMultipliedAlpha(textAlpha));
        g.drawFittedText(button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, 1);
    }

    if (disabled)
        g.endTransparencyLayer();
    if (keyboardFocused)
        synth::ui::paintFocusRingAlways(g, bounds, button, radius);
}

// The opaque colour a tick toggle's box sits on: an alert window's own surface, else the theme's window colour.
juce::Colour AppLookAndFeel::surfaceBehindTick(const juce::Component& button) const {
    if (const auto* alert = button.findParentComponentOfClass<juce::AlertWindow>())
        return alert->findColour(juce::AlertWindow::backgroundColourId).withAlpha(1.0f);
    return windowBackgroundFor(theme).withAlpha(1.0f);
}

// `focusRingOnly` paints just the ring, over a box a dimmed toggle already painted inside its layer.
void AppLookAndFeel::paintTickToggle(juce::Graphics& g, juce::ToggleButton& button, bool shouldDrawButtonAsHighlighted,
                                     bool keyboardFocused, bool focusRingOnly) {
    const auto& c = theme.colors;

    // The focus ring stands off the box by a gap (a ticked box is filled with the same accent, so a
    // ring touching it would merge into it). The box shrinks only when the row is too short for the
    // ring to fit inside the component.
    constexpr float kRingGap = 1.0f;
    const float ringExtent = kRingGap + synth::ui::focusRingThickness(theme);
    const float boxSize = juce::jmin(18.0f, (float)button.getHeight() - 2.0f * ringExtent);
    juce::Rectangle<float> box((float)synth::ui::kTickToggleBoxInset, ((float)button.getHeight() - boxSize) * 0.5f,
                               boxSize, boxSize);
    if (focusRingOnly) {
        if (keyboardFocused)
            synth::ui::paintFocusRingAlways(g, box.expanded(ringExtent), button, 4.0f + ringExtent);
        return;
    }

    // Toggled-on and hover ease (ButtonStateEase): the box fills and the tick fades in.
    const auto amounts = ButtonStateEase::update(button, shouldDrawButtonAsHighlighted, false);
    // The box is a mark on the window surface: its outline (off) and fill (on) are held to 3:1 against it, so a
    // theme's hairline border colour (made for card edges) does not leave the box invisible on a dark surface.
    const auto backdrop = surfaceBehindTick(button);
    const auto tickColour = synth::ui::readableOn(button.findColour(juce::ToggleButton::tickColourId), backdrop,
                                                  (float)synth::ui::kTickToggleMinContrast);
    const auto outlineColour = synth::ui::readableOn(button.findColour(juce::ToggleButton::tickDisabledColourId),
                                                     backdrop, (float)synth::ui::kTickToggleMinContrast);
    g.setColour(ButtonStateEase::mix(c.surface, tickColour, amounts.on));
    g.fillRoundedRectangle(box, 4.0f);

    g.setColour(ButtonStateEase::mix(outlineColour, tickColour, amounts.on));
    // The stroke lies inside the box (not centred on its edge), so its outer edge is the box's left edge exactly and
    // a one pixel line is one solid pixel column, not two half-covered ones.
    const float halfStroke = theme.metrics.borderWidth * 0.5f;
    g.drawRoundedRectangle(box.reduced(halfStroke), 4.0f - halfStroke, theme.metrics.borderWidth);

    if (amounts.on > 0.0f) {
        g.setColour(c.bg0.withMultipliedAlpha(amounts.on));
        juce::Path tick;
        tick.startNewSubPath(box.getX() + box.getWidth() * 0.25f, box.getCentreY());
        tick.lineTo(box.getX() + box.getWidth() * 0.45f, box.getY() + box.getHeight() * 0.7f);
        tick.lineTo(box.getX() + box.getWidth() * 0.78f, box.getY() + box.getHeight() * 0.28f);
        g.strokePath(tick, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    if (button.getButtonText().isNotEmpty()) {
        g.setColour(
            button.findColour(juce::ToggleButton::textColourId).withMultipliedAlpha(0.9f + 0.1f * amounts.hover));
        g.setFont(juce::Font(juce::FontOptions(theme.type.label + 2.0f)));
        g.drawFittedText(button.getButtonText(), button.getLocalBounds().withTrimmedLeft((int)boxSize + 10),
                         juce::Justification::centredLeft, 1);
    }

    if (keyboardFocused) {
        g.setColour(c.bg0);
        g.drawRoundedRectangle(box.expanded(kRingGap * 0.5f), 4.0f + kRingGap * 0.5f, kRingGap);
        synth::ui::paintFocusRingAlways(g, box.expanded(ringExtent), button, 4.0f + ringExtent);
    }
}

} // namespace synth::theme
