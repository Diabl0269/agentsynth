// PianoRollComponent: the header's controls after the view switch, and what a narrow header does with them. Play clip
// and the Set caption narrow first; then whole controls leave from the right for the More button's menu, so none is
// cut off or silently gone. Message thread only.
#include "PianoRollComponent.h"
#include "PianoRollFixes.h"
#include "PianoRollHeaderChip.h"
#include "PianoRollInternal.h"
#include "UI/Layout/ClipEditorHeader.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/HeaderMoreButton.h"
#include "UI/Layout/HearNotes.h"

namespace synth::ui {

namespace {
constexpr int kQuantiseAndScaleWidth = 24 + 2 + 24 + 2 + 24 + 2 + 50 + 2 + 72 + 4 + 50 + 2 + 24; // the carve below
constexpr int kHearNotesWidth = 24;
constexpr int kPlayClipWidth = 72; // the drum toolbar's Play clip slot
} // namespace

std::pair<int, int> PianoRollComponent::headerRestWidths() const {
    const int full =
        kPlayClipWidth + 4 + kHearNotesWidth + 4 + 4 + kQuantiseAndScaleWidth + 4 + detail::velocityGroupWidth(*this);
    return {full, full - (kPlayClipWidth - kHearNotesWidth) - detail::velocityCaptionSlot(*this)};
}

juce::Rectangle<int> PianoRollComponent::menuAnchor(juce::Rectangle<int> chip) const {
    return chip.isEmpty() ? moreButton_->getBounds() : chip;
}

void PianoRollComponent::layoutHeaderControls(juce::Rectangle<int> header, juce::Rectangle<int>& canvas, bool narrow) {
    const int playWidth = narrow ? kHearNotesWidth : kPlayClipWidth;
    clipLoop_->button().setBounds(header.removeFromLeft(playWidth).reduced(0, 2));
    header.removeFromLeft(4);
    hearNotes_->button().setBounds(header.removeFromLeft(kHearNotesWidth).reduced(2, 2));
    header.removeFromLeft(4);

    const bool overflow = header.getWidth() < headerRestWidths().second - kHearNotesWidth * 2 - 8;
    moreButton_->setVisible(overflow);
    moreButton_->setBounds(overflow ? header.removeFromRight(kHeaderMoreWidth).reduced(0, 2) : juce::Rectangle<int>());
    if (overflow)
        header.removeFromRight(4);

    // Six chips. The GAPS carry meaning: 4 px separates groups, 2 px separates members of one
    // group, so "the three quantise verbs" (position, length, pitch — the order the feature was
    // designed in) read as one cluster and "scale + its row filter" as another. Every glyph chip is
    // the same 24 px so the row reads as a toolbar rather than a ransom note.
    bool room = true;
    const auto chip = [&](int gap, int width) {
        room = room && header.getWidth() >= gap + width;
        if (!room)
            return juce::Rectangle<int>();
        header.removeFromLeft(gap);
        return header.removeFromLeft(width).reduced(2, 2);
    };
    quantiseButtonBounds_ = chip(0, 24);
    quantiseLengthButtonBounds_ = chip(2, 24);
    quantisePitchButtonBounds_ = chip(2, 24);
    grooveButtonBounds_ = chip(2, 50);
    functionsButtonBounds_ = chip(2, 72);
    scaleButtonBounds_ = chip(4, 50);
    scaleFilterButtonBounds_ = chip(2, 24);
    // The Velocity + Humanize chips (next along), the value box (the header's right end) and the
    // velocity strip (the canvas's bottom band) — see PianoRollVelocity.cpp.
    const int group = detail::velocityGroupWidth(*this) - (narrow ? detail::velocityCaptionSlot(*this) : 0);
    layoutVelocityControls(header, canvas, !narrow, room && header.getWidth() >= 4 + group);
}

// What the header had no room for, each with its chip's own state and action.
void PianoRollComponent::fillMoreMenu(juce::PopupMenu& menu) {
    juce::Component::SafePointer<PianoRollComponent> safe(this);
    const auto add = [&](HeaderButtonId id, const juce::String& text, bool enabled, bool ticked) {
        if (!headerButtonBoundsFor(id).isEmpty())
            return;
        const auto pick = [safe, id] {
            if (safe != nullptr)
                safe->activateHeaderButton(id);
        };
        if (fixes_->isLit(id))
            fixes_->addMoreRow(menu, id, text, ticked, pick);
        else
            menu.addItem(text, enabled, ticked, pick);
    };
    add(HeaderButtonId::Quantise, "Quantise note starts", isQuantiseEnabled(), false);
    add(HeaderButtonId::QuantiseLength, "Quantise note lengths", isQuantiseEnabled(), false);
    add(HeaderButtonId::QuantisePitches, "Quantise pitches to the scale", true, false);
    add(HeaderButtonId::Groove, "Groove...", true, false);
    add(HeaderButtonId::Functions, "Functions...", true, false);
    add(HeaderButtonId::Scale, "Scale panel", true, scalePanelVisible_);
    add(HeaderButtonId::ScaleFilter, "Show only scale notes", true, isScaleFilterOn());
    add(HeaderButtonId::Velocity, "Velocity lane", true, velocityLaneVisible_);
    add(HeaderButtonId::Humanize, "Humanize...", true, false);
    if (velocityBox_.getWidth() == 0) {
        juce::PopupMenu values;
        for (const int velocity : {127, 100, 80, 64, 40, 20})
            values.addItem(juce::String(velocity), [safe, velocity] {
                if (safe != nullptr)
                    safe->applyVelocityValueText(juce::String(velocity));
            });
        menu.addSubMenu("Set velocity", values);
    }
}

} // namespace synth::ui
