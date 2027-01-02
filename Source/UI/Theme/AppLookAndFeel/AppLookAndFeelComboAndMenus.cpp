#include "AppLookAndFeel.h"

#include "UI/Layout/DestructiveRow.h"
#include "UI/Layout/FocusRing.h"

namespace synth::theme {

// Concern: combo boxes and popup menus.

// A 2-segment "v" stroked in `colour`; the combo box's own chevron and the routing pane's chip combos share it.
void paintComboChevron(juce::Graphics& g, juce::Point<float> centre, juce::Colour colour) {
    constexpr float kArrowSize = 5.0f; // half-width
    juce::Path chevron;
    chevron.startNewSubPath(centre.x - kArrowSize, centre.y - kArrowSize * 0.4f);
    chevron.lineTo(centre.x, centre.y + kArrowSize * 0.6f);
    chevron.lineTo(centre.x + kArrowSize, centre.y - kArrowSize * 0.4f);
    g.setColour(colour);
    g.strokePath(chevron, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

namespace {
bool isCompactCombo(const juce::ComboBox& box) {
    return (bool)box.getProperties().getWithDefault(AppLookAndFeel::kCompactComboProperty, false);
}
} // namespace

void AppLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown, int /*buttonX*/,
                                  int /*buttonY*/, int /*buttonW*/, int /*buttonH*/, juce::ComboBox& box) {
    const auto& c = theme.colors;
    const auto& m = theme.metrics;
    const bool enabled = box.isEnabled() && !paintsDimmed(box); // a dimmed combo stays operable, painted greyed

    auto bounds = juce::Rectangle<float>(0, 0, (float)width, (float)height).reduced(0.5f);

    // Fill keyed by state: pressed → raised surface; disabled → dimmed surface; else surface.
    juce::Colour fill = c.surface;
    if (!enabled)
        fill = c.surface.withAlpha(0.5f);
    else if (isButtonDown)
        fill = c.surfaceHi;
    g.setColour(fill);
    g.fillRoundedRectangle(bounds, m.pillRadius);

    // Outline: the themed border; the keyboard-focus ring is the shared one, painted last (below) so every select in
    // the app shows the same ring a button does.
    g.setColour(box.findColour(juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle(bounds, m.pillRadius, m.borderWidth);

    // Chevron: dimmed when disabled.
    auto arrowCol = box.findColour(juce::ComboBox::arrowColourId);
    if (!isCompactCombo(box))
        paintComboChevron(g, {(float)width - 14.0f, (float)height * 0.5f},
                          enabled ? arrowCol : arrowCol.withMultipliedAlpha(0.4f));

    // Waveform icon: if the selected item carries a Drawable icon, render it inside the closed
    // combo box to the left of the text label (which positionComboBoxText positions at x=8).
    // We iterate the root menu to find the item matching the current selection.
    const int selectedId = box.getSelectedId();
    if (selectedId > 0) {
        const juce::PopupMenu* rootMenu = box.getRootMenu();
        if (rootMenu != nullptr) {
            juce::PopupMenu::MenuItemIterator it(*rootMenu, false);
            while (it.next()) {
                const auto& item = it.getItem();
                if (item.itemID == selectedId && item.image != nullptr) {
                    constexpr int kIconSize = 14;
                    // Place the icon at x=6, vertically centred. positionComboBoxText shifts
                    // the text label right to x=24 (6 + 14 px icon + 4 px gap) when an icon is present.
                    const int iconX = 6;
                    const int iconY = (height - kIconSize) / 2;
                    auto iconBounds =
                        juce::Rectangle<float>((float)iconX, (float)iconY, (float)kIconSize, (float)kIconSize);
                    g.saveState();
                    g.reduceClipRegion(iconBounds.toNearestInt());
                    item.image->drawWithin(g, iconBounds, juce::RectanglePlacement::centred, 1.0f);
                    g.restoreState();
                    break;
                }
            }
        }
    }

    synth::ui::paintFocusRing(g, juce::Rectangle<float>(0, 0, (float)width, (float)height), box, m.pillRadius);
}

void AppLookAndFeel::drawComboBoxTextWhenNothingSelected(juce::Graphics& g, juce::ComboBox& box, juce::Label& label) {
    g.setColour(box.findColour(juce::ComboBox::textColourId).withMultipliedAlpha(0.4f));
    g.setFont(label.getFont());
    g.drawFittedText(box.getTextWhenNothingSelected(), label.getBounds(), label.getJustificationType(), 1);
}

void AppLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    // If the selected item carries a Drawable icon, shift the text label right to leave room
    // for the ~14 px icon (painted in drawComboBox) plus a 4 px gap.
    int leftOffset = kComboTextLeftInset;
    const int selectedId = box.getSelectedId();
    if (selectedId > 0) {
        const juce::PopupMenu* rootMenu = box.getRootMenu();
        if (rootMenu != nullptr) {
            juce::PopupMenu::MenuItemIterator it(*rootMenu, false);
            while (it.next()) {
                const auto& item = it.getItem();
                if (item.itemID == selectedId) {
                    if (item.image != nullptr)
                        leftOffset = 6 + 14 + 4; // iconX + kIconSize + gap
                    break;
                }
            }
        }
    }
    if (isCompactCombo(box)) {
        label.setBounds(1, 1, box.getWidth() - 2, box.getHeight() - 2);
        label.setJustificationType(juce::Justification::centred);
        label.setBorderSize(juce::BorderSize<int>(0));
        label.setFont(getComboBoxFont(box));
        return;
    }
    label.setBounds(leftOffset, 1, box.getWidth() - leftOffset - kComboTextRightInset, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

juce::Font AppLookAndFeel::getComboBoxFont(juce::ComboBox& box) {
    return juce::Font(juce::FontOptions(theme.type.label + (isCompactCombo(box) ? -1.5f : 2.0f)));
}

// Width = widest item text + the label's insets, which are whatever the active look-and-feel's
// positionComboBoxText applies (probed on a scratch combo so a stock look-and-feel works too).
int AppLookAndFeel::comboBoxWidthToFitItems(juce::ComboBox& box) {
    auto& lf = box.getLookAndFeel();
    const auto font = lf.getComboBoxFont(box);
    int textWidth = 0;
    for (int i = 0; i < box.getNumItems(); ++i)
        textWidth = juce::jmax(textWidth, juce::GlyphArrangement::getStringWidthInt(font, box.getItemText(i)));

    constexpr int kProbeWidth = 400;
    juce::Label probe;
    probe.setBounds(0, 0, kProbeWidth, 20);
    juce::ComboBox scratch;
    scratch.setBounds(0, 0, kProbeWidth, 20);
    if (isCompactCombo(box))
        scratch.getProperties().set(kCompactComboProperty, true);
    lf.positionComboBoxText(scratch, probe);
    const int insets = scratch.getWidth() - probe.getWidth() + probe.getBorderSize().getLeftAndRight();
    return textWidth + insets;
}

void AppLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height) {
    const auto& c = theme.colors;
    const auto& m = theme.metrics;
    auto bounds = juce::Rectangle<float>(0, 0, (float)width, (float)height);
    // Opaque even where a "glass" theme's surface is not: the panel behind must not read through the rows.
    g.setColour(windowBackgroundFor(theme));
    g.fillRoundedRectangle(bounds, m.cornerRadius * 0.6f);
    g.setColour(c.border);
    g.drawRoundedRectangle(bounds.reduced(0.5f), m.cornerRadius * 0.6f, m.borderWidth);
}

void AppLookAndFeel::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator,
                                       bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                                       const juce::String& text, const juce::String& shortcutKeyText,
                                       const juce::Drawable* icon, const juce::Colour* textColour) {
    const auto& c = theme.colors;
    const auto& m = theme.metrics;

    if (isSeparator) {
        g.setColour(c.border);
        g.fillRect(area.reduced(6, area.getHeight() / 2).withHeight(1));
        return;
    }

    const bool destructive = textColour != nullptr && *textColour == synth::ui::kDestructiveRowMarker;

    // Highlight only a live (active) item under the cursor.
    if (isHighlighted && isActive) {
        g.setColour(destructive ? synth::ui::destructiveHoverFill(theme) : c.accent.withAlpha(0.22f));
        g.fillRoundedRectangle(area.toFloat().reduced(2.0f, 1.0f), m.cornerRadius * 0.6f);
    }

    // Text colour: explicit override > active primary > disabled dim.
    juce::Colour col = textColour != nullptr ? *textColour : (isActive ? c.textPrimary : c.textDisabled);
    if (destructive)
        col = isActive ? synth::ui::destructiveInk(theme) : c.textDisabled;
    g.setColour(col);
    g.setFont(juce::Font(juce::FontOptions(theme.type.label + 2.5f)));

    auto textArea = area.reduced(10, 0);

    // Drawn checkmark (no Unicode glyph — avoids font-dependent rendering).
    // Skipped when the item has an icon: the glyph + the closed-combo selection already
    // communicate the choice, and drawing both causes a visual overlap.
    if (isTicked && icon == nullptr) {
        const auto tickArea =
            juce::Rectangle<float>((float)area.getX() + 4.0f, (float)area.getY(), 18.0f, (float)area.getHeight());
        juce::Path tick;
        tick.startNewSubPath(tickArea.getX() + tickArea.getWidth() * 0.2f, tickArea.getCentreY());
        tick.lineTo(tickArea.getX() + tickArea.getWidth() * 0.42f,
                    tickArea.getCentreY() + tickArea.getHeight() * 0.18f);
        tick.lineTo(tickArea.getX() + tickArea.getWidth() * 0.78f,
                    tickArea.getCentreY() - tickArea.getHeight() * 0.22f);
        g.setColour(c.accent);
        g.strokePath(tick, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(col);

        // Shift text right so it does not overlap the checkmark tick
        textArea = textArea.withTrimmedLeft(16);
    }

    // Waveform glyph icon: paint a ~14x14 Drawable to the left of the text.
    if (icon != nullptr) {
        constexpr int kIconSize = 14;
        const int iconX = textArea.getX();
        const int iconY = area.getY() + (area.getHeight() - kIconSize) / 2;
        auto iconBounds = juce::Rectangle<float>((float)iconX, (float)iconY, (float)kIconSize, (float)kIconSize);
        g.saveState();
        g.reduceClipRegion(iconBounds.toNearestInt());
        icon->drawWithin(g, iconBounds, juce::RectanglePlacement::centred, 1.0f);
        g.restoreState();
        // Shift text right so it doesn't overlap the icon (icon width + 4px gap).
        textArea = textArea.withTrimmedLeft(kIconSize + 4);
    }

    if (destructive && icon == nullptr) {
        const auto bin = textArea.removeFromLeft(synth::ui::kDestructiveGlyphSize + synth::ui::kDestructiveGlyphGap);
        synth::ui::paintBinGlyph(g, bin.withWidth(synth::ui::kDestructiveGlyphSize).toFloat(), col);
    }

    g.drawText(text, textArea, juce::Justification::centredLeft, true);

    // Submenu arrow takes priority over the shortcut readout on the right edge.
    if (hasSubMenu) {
        const float ax = (float)area.getRight() - 12.0f;
        const float ay = (float)area.getCentreY();
        const float h = 4.0f;
        juce::Path arrow;
        arrow.startNewSubPath(ax - 2.0f, ay - h);
        arrow.lineTo(ax + 2.0f, ay);
        arrow.lineTo(ax - 2.0f, ay + h);
        g.setColour(c.textMuted);
        g.strokePath(arrow, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    } else if (shortcutKeyText.isNotEmpty()) {
        g.setColour(c.textMuted);
        g.drawText(shortcutKeyText, textArea, juce::Justification::centredRight, true);
    }
}

} // namespace synth::theme
