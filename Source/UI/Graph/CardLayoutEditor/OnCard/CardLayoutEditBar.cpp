// CardLayoutEditBar.cpp -- Preset, Apply to, Cancel and Done, as a chip floating above the card.
#include "CardLayoutEditBar.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {

constexpr int kColumnsIndex = 1; // the switch's second side

} // namespace

CardLayoutEditBar::CardLayoutEditBar() {
    setTitle("Layout editing");
    setFocusContainerType(FocusContainerType::focusContainer);
    preset_.setTitle("Preset");
    preset_.setTooltip("Save, load or reset this card's layout");
    preset_.setTriggeredByPopupMenuClicks(true);
    preset_.onClick = [this] {
        if (onPreset)
            onPreset();
    };
    applyTo_.setTitle("Apply to");
    applyTo_.setTooltip("Choose which cards this layout changes");
    applyTo_.setTriggeredByPopupMenuClicks(true);
    applyTo_.onClick = [this] {
        if (onApplyTo)
            onApplyTo();
    };
    header_.setTitle("Header");
    header_.setTooltip("Choose the icon, the title size, the colour and what stands between the ports");
    header_.onClick = [this] {
        if (onHeader)
            onHeader();
    };
    cancel_.setTitle("Cancel");
    cancel_.setTooltip("Undo everything since Edit layout (Esc)");
    cancel_.onClick = [this] {
        if (onCancel)
            onCancel();
    };
    done_.setTitle("Done");
    done_.setTooltip("Keep the layout");
    done_.onClick = [this] {
        if (onDone)
            onDone();
    };
    arrange_.setTooltip("Rows: one module to a row. Columns: modules side by side. (Left and Right arrows)");
    arrange_.setGlidesSelection(true); // with the controls it rearranges
    arrange_.onChange = [this](int index) {
        if (onArrange)
            onArrange(index == kColumnsIndex ? FaceArrangement::Columns : FaceArrangement::Rows);
    };
    addAndMakeVisible(preset_);
    addAndMakeVisible(applyTo_);
    addChildComponent(arrange_);
    addChildComponent(header_);
    addAndMakeVisible(cancel_);
    addAndMakeVisible(done_);
}

void CardLayoutEditBar::setScopeButtonsShown(bool shown) {
    preset_.setVisible(shown);
    applyTo_.setVisible(shown);
}

void CardLayoutEditBar::setArrangeShown(bool shown) { showPart(arrange_, shown); }

void CardLayoutEditBar::setHeaderShown(bool shown) { showPart(header_, shown); }

void CardLayoutEditBar::showPart(juce::Component& part, bool shown) {
    if (shown == part.isVisible())
        return;
    part.setVisible(shown);
    if (auto* tab = getParentComponent())
        tab->resized();
    resized();
}

void CardLayoutEditBar::setArrangement(std::optional<FaceArrangement> arrangement) {
    if (arrangement.has_value())
        arrange_.setSelectedIndex(*arrangement == FaceArrangement::Columns ? kColumnsIndex : 0,
                                  juce::dontSendNotification);
    else
        arrange_.clearSelection();
}

int CardLayoutEditBar::preferredWidth() const {
    return (preset_.isVisible() ? kMinWidth : kButtonWidth * 2 + kGap + 16) +
           (arrange_.isVisible() ? kArrangeWidth + kGap : 0) + (header_.isVisible() ? kButtonWidth + kGap : 0);
}

// Done is the primary action: the accent fill, with the text every accent-filled button has.
void CardLayoutEditBar::parentHierarchyChanged() { lookAndFeelChanged(); }

void CardLayoutEditBar::lookAndFeelChanged() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    done_.setColour(juce::TextButton::buttonColourId, colours.accent);
    done_.setColour(juce::TextButton::textColourOffId, done_.findColour(juce::TextButton::textColourOnId));
}

namespace {

// The colour drawModulePanelBody paints a card's header band: surfaceHi, except on a glass card, whose band is a white
// wash over the body and its top highlight.
juce::Colour headerBandColour(const synth::theme::Theme& theme) {
    const auto& tr = theme.treatment;
    if (tr.style != synth::theme::ThemeStyle::Glass || tr.depth == synth::theme::DepthLevel::Flat)
        return theme.colors.surfaceHi;
    return theme.colors.surface.overlaidWith(juce::Colours::white.withAlpha(0.05f * tr.blur + 0.05f))
        .overlaidWith(juce::Colours::white.withAlpha(0.05f));
}

} // namespace

// Opaque in the card header's colour, rounded at all four corners, with its own closed accent outline.
void CardLayoutEditBar::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto area = getLocalBounds().toFloat();
    g.setColour(headerBandColour(theme));
    g.fillRoundedRectangle(area, kCornerRadius);
    g.setColour(theme.colors.accent);
    g.drawRoundedRectangle(area.reduced(kStroke * 0.5f), kCornerRadius - kStroke * 0.5f, kStroke);
}

void CardLayoutEditBar::resized() {
    auto area = getLocalBounds().reduced(8, 0).withY((kHeight - kButtonHeight) / 2).withHeight(kButtonHeight);
    const bool narrow = header_.isVisible() && getWidth() < preferredWidth();
    const int gap = narrow ? kNarrowGap : kGap;
    done_.setBounds(area.removeFromRight(narrow ? kNarrowDoneWidth : kButtonWidth));
    area.removeFromRight(gap);
    cancel_.setBounds(area.removeFromRight(narrow ? kNarrowCancelWidth : kButtonWidth));
    area.removeFromRight(gap);
    if (header_.isVisible()) {
        header_.setBounds(area.removeFromRight(narrow ? kNarrowHeaderWidth : kButtonWidth));
        area.removeFromRight(gap);
    }
    if (arrange_.isVisible()) {
        arrange_.setBounds(area.removeFromRight(std::min(kArrangeWidth, area.getWidth())));
        area.removeFromRight(gap);
    }
    applyTo_.setBounds(area.removeFromRight(kApplyToWidth));
    area.removeFromRight(kGap);
    preset_.setBounds(area.removeFromRight(kPresetWidth));
}

CardLayoutEditTab::CardLayoutEditTab(CardLayoutEditBar& bar)
    : bar_(bar) {
    setInterceptsMouseClicks(false, true);
    addAndMakeVisible(bar_);
}

juce::Rectangle<int> CardLayoutEditTab::restingBarBounds() const {
    const int width = std::min(getWidth(), bar_.preferredWidth());
    return {(getWidth() - width) / 2, kGlow, width, CardLayoutEditBar::kHeight};
}

void CardLayoutEditTab::setGrow(float scale) {
    grow_ = juce::jmax(0.0f, scale);
    resized();
}

void CardLayoutEditTab::resized() {
    bar_.setBounds(restingBarBounds());
    // About the bar's bottom centre where it meets the card's top edge (this component's foot), in the parent's pixels.
    const auto pivot = juce::Point<float>((float)getX() + (float)getWidth() * 0.5f, (float)(getY() + kRoom));
    setTransform(grow_ == 1.0f ? juce::AffineTransform()
                               : juce::AffineTransform::scale(grow_, grow_, pivot.x, pivot.y));
    repaint();
}

// The glow is drawn pixel by pixel rather than as a DropShadow: its reach is kGlow above the bar, but to each side and
// below it only as far as there is room (the holder's edge, the card's top edge), so it fades to nothing there instead
// of ending in a straight cut or washing over the card's title.
void CardLayoutEditTab::paint(juce::Graphics& g) {
    if (grow_ <= 0.0f || getWidth() <= 0)
        return;
    const auto bar = bar_.getBounds().toFloat();
    const float radius = CardLayoutEditBar::kCornerRadius;
    const auto core = bar.reduced(radius);
    const float above = juce::jmin((float)kGlow, bar.getY());
    const float below = juce::jmax(0.0f, (float)kRoom - bar.getBottom());
    const float left = juce::jmin((float)kGlow, bar.getX());
    const float right = juce::jmin((float)kGlow, (float)getWidth() - bar.getRight());
    const auto accent = synth::theme::themeOf(*this).colors.accent;
    juce::Image glow(juce::Image::ARGB, getWidth(), kRoom, true);
    {
        juce::Image::BitmapData data(glow, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < glow.getHeight(); ++y)
            for (int x = 0; x < glow.getWidth(); ++x) {
                const juce::Point<float> at((float)x + 0.5f, (float)y + 0.5f);
                const auto off = at - core.getConstrainedPoint(at);
                const float length = off.getDistanceFromOrigin();
                if (length <= radius)
                    continue; // under the bar
                const float acrossReach = off.x < 0.0f ? left : right;
                const float downReach = off.y < 0.0f ? above : below;
                if ((off.x != 0.0f && acrossReach <= 0.0f) || (off.y != 0.0f && downReach <= 0.0f))
                    continue;
                const float across = off.x != 0.0f ? off.x / length / acrossReach : 0.0f;
                const float down = off.y != 0.0f ? off.y / length / downReach : 0.0f;
                const float t = (length - radius) * std::hypot(across, down);
                if (t < 1.0f)
                    data.setPixelColour(x, y, accent.withAlpha(kGlowAlpha * (1.0f - t) * (1.0f - t)));
            }
    }
    g.drawImageAt(glow, 0, 0);
}

} // namespace synth::ui
