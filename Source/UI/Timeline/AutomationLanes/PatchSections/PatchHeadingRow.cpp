#include "UI/Timeline/AutomationLanes/PatchSections/PatchHeadingRow.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Layout/RenameKey.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchSection.h"

namespace synth::ui {

namespace {
constexpr float kNameFontSize = 12.0f;
constexpr float kCountFontSize = 9.5f;
constexpr int kGap = 6;

juce::String moduleCountText(int count) { return juce::String(count) + (count == 1 ? " module" : " modules"); }

class HeadingAccessibilityHandler : public juce::AccessibilityHandler {
public:
    explicit HeadingAccessibilityHandler(PatchHeadingRow& row)
        : juce::AccessibilityHandler(row, juce::AccessibilityRole::listItem,
                                     juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press,
                                                                            [&row] {
                                                                                if (row.onToggle)
                                                                                    row.onToggle();
                                                                            }))
        , row_(row) {}

    juce::AccessibleState getCurrentState() const override {
        const auto state = juce::AccessibilityHandler::getCurrentState().withExpandable();
        return row_.isExpanded() ? state.withExpanded() : state.withCollapsed();
    }

private:
    PatchHeadingRow& row_;
};
} // namespace

PatchHeadingRow::PatchHeadingRow() {
    setComponentID("patchHeadingRow");
    setWantsKeyboardFocus(true);
    arrow_.onClick = [this] {
        if (onToggle)
            onToggle();
    };
    addAndMakeVisible(arrow_);
}

// The tooltip tells apart two voices of one name, and says who plays a shared module.
void PatchHeadingRow::setSection(const PatchSection& section, int laneCount, bool expanded) {
    name_ = section.name;
    // A voice or bus is named after the module its key holds (a voice after its group, when it has one).
    const bool named = section.key.startsWith("voice:") || (section.key.startsWith("bus:") && section.name != "Master");
    getProperties().set(kRenameNodeProperty,
                        named ? section.key.fromFirstOccurrenceOf(":", false, false) : juce::String());
    moduleCount_ = section.chain.size();
    laneCount_ = laneCount;
    setTitle(name_ + ", " + laneCountBadgeText(laneCount));
    setDescription(moduleCountText(moduleCount_) + ": " + section.chain.joinIntoString(", "));
    setTooltip(section.kind == PatchSection::Kind::Shared && !section.users.isEmpty()
                   ? "Used by " + section.users.joinIntoString(", ")
                   : section.chain.joinIntoString(", "));
    arrow_.setState(expanded, name_, laneCount);
    repaint();
}

void PatchHeadingRow::resized() {
    arrow_.setBounds(kIndent, (getHeight() - TrackFoldArrow::kSize) / 2, TrackFoldArrow::kSize, TrackFoldArrow::kSize);
}

void PatchHeadingRow::paint(juce::Graphics& g) {
    const auto& colours = synth::theme::themeOf(*this).colors;
    g.fillAll(colours.surface);
    g.setColour(colours.border);
    g.drawHorizontalLine(getHeight() - 1, static_cast<float>(kIndent), static_cast<float>(getWidth()));
    auto row = getLocalBounds().withTrimmedLeft(kIndent + TrackFoldArrow::kSize + kGap).withTrimmedRight(kGap);
    const int badgeWidth = laneCountBadgeWidth(laneCount_);
    paintLaneCountBadge(g, row.removeFromRight(badgeWidth).withSizeKeepingCentre(badgeWidth, 14), laneCount_, *this);
    row.removeFromRight(kGap);

    const juce::Font nameFont{juce::FontOptions(kNameFontSize, juce::Font::bold)};
    const int nameWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(nameFont, name_)) + kGap;
    g.setColour(colours.textPrimary);
    g.setFont(nameFont);
    g.drawText(name_, row.removeFromLeft(juce::jmin(nameWidth, row.getWidth())), juce::Justification::centredLeft,
               true);
    g.setColour(colours.textMuted);
    g.setFont(juce::Font(juce::FontOptions(kCountFontSize)));
    g.drawText(moduleCountText(moduleCount_), row, juce::Justification::centredLeft, true);
}

void PatchHeadingRow::paintOverChildren(juce::Graphics& g) {
    synth::ui::paintFocusRing(g, getLocalBounds().toFloat(), *this, 3.0f);
}

void PatchHeadingRow::mouseDown(const juce::MouseEvent&) { grabKeyboardFocus(); }

bool PatchHeadingRow::keyPressed(const juce::KeyPress& key) {
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isAltDown() || mods.isCtrlDown())
        return false;
    if (key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::downKey)) {
        if (onFocusMoveRequested)
            onFocusMoveRequested(key.isKeyCode(juce::KeyPress::upKey) ? -1 : 1);
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::returnKey) ||
        juce::CharacterFunctions::toLowerCase(key.getTextCharacter()) == 'a') {
        if (onToggle)
            onToggle();
        return true;
    }
    return false;
}

void PatchHeadingRow::focusGained(FocusChangeType) {
    repaint();
    if (onKeyboardFocused)
        onKeyboardFocused();
}

void PatchHeadingRow::focusLost(FocusChangeType) { repaint(); }

std::unique_ptr<juce::AccessibilityHandler> PatchHeadingRow::createAccessibilityHandler() {
    return std::make_unique<HeadingAccessibilityHandler>(*this);
}

} // namespace synth::ui
