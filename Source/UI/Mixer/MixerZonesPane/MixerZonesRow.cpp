// Concern: the Zones pane's row, eye toggle and group heading -- their painting,
// accessibility text and mouse handling.
#include "MixerZonesRow.h"

#include "UI/Layout/DragCursor.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Layout/ReorderDrag/ReorderLiftLook.h"
#include "UI/Layout/SearchMatch.h"
#include "UI/Layout/UIAnimation.h"
#include <utility>

namespace synth::ui {

namespace {
constexpr int kEyeWidth = 24;
constexpr int kSwatchWidth = 8;
constexpr int kInset = 6;
} // namespace

MixerZonesEye::MixerZonesEye()
    : IconButton("Visibility", synth::theme::Glyph::EyeHidden, Style::Bare) {
    setGlyphWhenOn(synth::theme::Glyph::EyeOpen); // the toggle state is "shown"
    setOnTone(OnTone::Plain);                     // a shown channel is the normal case, not a lit one
    setClickingTogglesState(false);
    setWantsKeyboardFocus(false);
    setDescription("Shows or hides this channel in the mixer. Alt-click shows only this channel.");
}

void MixerZonesEye::mouseDown(const juce::MouseEvent& e) {
    if (onPress)
        onPress();
    IconButton::mouseDown(e);
}

void MixerZonesEye::clicked(const juce::ModifierKeys& mods) {
    if (mods.isAltDown() && onSoloShow)
        onSoloShow();
    else if (onToggle)
        onToggle();
}

MixerZonesRow::MixerZonesRow(Hooks hooks)
    : hooks_(std::move(hooks))
    , colourGlide_(std::make_unique<RestoredColourGlide>(*this)) {
    setWantsKeyboardFocus(false);
    setMouseCursor(dragGrabCursor());
    addAndMakeVisible(eye_);
    eye_.onPress = [this] {
        if (hooks_.onPress)
            hooks_.onPress(channel_.id);
    };
    eye_.onToggle = [this] {
        if (hooks_.onToggleHidden)
            hooks_.onToggleHidden(channel_.id);
    };
    eye_.onSoloShow = [this] {
        if (hooks_.onSoloShow)
            hooks_.onSoloShow(channel_.id);
    };
}

MixerZonesRow::~MixerZonesRow() = default;

void MixerZonesRow::setColour(juce::Colour colour, bool restored) {
    const auto was = std::exchange(channel_.colour, colour);
    if (was == colour)
        return;
    if (was.getAlpha() == 0 || colour.getAlpha() == 0)
        colourGlide_->forget(0); // a new row, or Direct's empty swatch: nothing to ease from or to
    else
        colourGlide_->note(0, was, colour, restored);
    repaint();
}

juce::Colour MixerZonesRow::getDrawnColour() const { return colourGlide_->drawn(0, channel_.colour); }

void MixerZonesRow::setChannel(const MixerZoneChannel& channel, bool restored) {
    setColour(channel.colour, restored);
    channel_ = channel;
    const bool master = channel_.kind == MixerZoneChannelKind::Master;
    juce::String zone = channel_.zone == synth::MixerZone::Left    ? "Left zone"
                        : channel_.zone == synth::MixerZone::Right ? "Right zone"
                                                                   : "Scrolling";
    setTitle(channel_.name);
    setComponentID("mixerZoneRow:" + channel_.name); // test mode finds the row by it
    setDescription(zone + (channel_.hidden ? ", hidden. " : ". ") +
                   "Drag to another group to pin it, or press Alt+Up or Alt+Down. Space shows or hides it.");
    eye_.setToggleState(!channel_.hidden, juce::dontSendNotification);
    eye_.setEnabled(!master);
    eye_.setTitle(channel_.name + " visibility");
    eye_.setTooltip(master ? "Master cannot be hidden"
                           : formatShortcutHint(juce::String(channel_.hidden ? "Show " : "Hide ") + channel_.name,
                                                hideShortcutText_) +
                                 " (Alt-click: show only this channel)");
    repaint();
}

void MixerZonesRow::setHighlightQuery(const juce::String& query) {
    if (query == highlightQuery_)
        return;
    highlightQuery_ = query;
    repaint();
}

void MixerZonesRow::setLift(float lift) {
    if (lift == lift_)
        return;
    lift_ = lift;
    repaint();
}

void MixerZonesRow::setKeyboardCursor(bool shown) {
    if (shown == cursor_)
        return;
    cursor_ = shown;
    repaint();
}

void MixerZonesRow::resized() { eye_.setBounds(getLocalBounds().removeFromRight(kEyeWidth)); }

void MixerZonesRow::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto surface = theme.colors.surfaceHi;
    const auto text = theme.colors.textPrimary;
    const auto accent = theme.colors.accent;

    auto bounds = getLocalBounds();
    if (lift_ > 0.0f) {
        paintReorderLift(g, bounds.toFloat(), lift_, surface, accent);
    } else if (isMouseOver(true)) {
        g.setColour(surface.withAlpha(0.6f));
        g.fillRoundedRectangle(bounds.toFloat().reduced(1.0f), 3.0f);
    }

    if (cursor_ && focusMarksShown()) {
        g.setColour(accent);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 3.0f, 1.5f);
    }

    const float dim = channel_.hidden ? 0.45f : 1.0f;
    bounds.removeFromRight(kEyeWidth);
    bounds.removeFromLeft(kInset);
    g.setColour(getDrawnColour().withMultipliedAlpha(dim));
    g.fillRoundedRectangle(bounds.removeFromLeft(kSwatchWidth).reduced(0, 6).toFloat(), 2.0f);
    bounds.removeFromLeft(kInset);
    drawSearchHighlightedText(g, channel_.name, highlightQuery_, bounds, juce::Font(juce::FontOptions(12.0f)),
                              text.withMultipliedAlpha(dim), accent.withAlpha(0.28f), accent);
}

void MixerZonesRow::mouseDown(const juce::MouseEvent& e) {
    if (hooks_.onPress)
        hooks_.onPress(channel_.id);
    if (hooks_.onGrab && !e.mods.isPopupMenu())
        hooks_.onGrab(channel_.id, e);
}

void MixerZonesRow::mouseDrag(const juce::MouseEvent& e) {
    if (hooks_.onDrag && !e.mods.isPopupMenu())
        hooks_.onDrag(e);
}

void MixerZonesRow::mouseUp(const juce::MouseEvent& e) {
    if (hooks_.onRelease)
        hooks_.onRelease(e);
}

MixerZonesGroupHeader::MixerZonesGroupHeader(synth::MixerZone zone)
    : zone_(zone) {
    setInterceptsMouseClicks(false, false);
    setTitle(titleFor(zone));
    setComponentID("mixerZoneHeader:" + titleFor(zone));
}

juce::String MixerZonesGroupHeader::titleFor(synth::MixerZone zone) {
    switch (zone) {
    case synth::MixerZone::Left:
        return "Left zone";
    case synth::MixerZone::Right:
        return "Right zone";
    case synth::MixerZone::Scrolling:
        break;
    }
    return "Scrolling";
}

void MixerZonesGroupHeader::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.setColour(theme.colors.textMuted);
    g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    g.drawText(getDisplayText(), getLocalBounds().withTrimmedLeft(kInset), juce::Justification::bottomLeft, false);
}

} // namespace synth::ui
