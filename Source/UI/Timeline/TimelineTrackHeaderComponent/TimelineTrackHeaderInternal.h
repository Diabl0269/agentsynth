// TimelineTrackHeaderInternal.h
//
// Private height keys and per-TrackKind badge helpers shared by the TimelineTrackHeaderComponent*.cpp units (the
// test accessors in TimelineTrackHeaderComponent.cpp and the badge painting in
// TimelineTrackHeaderComponentPaint.cpp). Not registered as a CMake source -- header only.
// `inline` so each unit resolves to one definition.
#pragma once

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

#include "Timeline/TimelineDoc/TimelineDoc.h"

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {
class PluginOffBadge;
class TrackTakesButton;
class TimelineTrackHeaderComponent;
} // namespace synth::ui

namespace synth::ui::detail {

// The height keys when no ShortcutManager is installed (the row's keys and menu, and the resize strip's tooltip).
inline const juce::KeyPress kIncreaseHeightKey('=', juce::ModifierKeys::altModifier, 0);
inline const juce::KeyPress kDecreaseHeightKey('-', juce::ModifierKeys::altModifier, 0);
inline const juce::KeyPress kResetHeightKey('0', juce::ModifierKeys::altModifier, 0);

// Places the switched-off-plugin badge at the right end of `row` (its slot opens and closes with its fade) and
// removes its slot and gap from `row`. Defined in TimelineTrackHeaderComponent.cpp, so the layout unit need not
// include the badge header.
void layoutPluginOffBadge(PluginOffBadge& badge, juce::Rectangle<int>& row, int gap);

// Places the Takes button at the right end of `row` when it is showing, `gap` before what follows, and removes its slot
// from `row`. Defined in TimelineTrackHeaderComponentTakes.cpp.
void layoutTakesButton(TrackTakesButton* button, juce::Rectangle<int>& row, int gap);

// `menu` with "Ask Synthy about this" at its end: picking it selects the header's track unless it is selected already.
// Defined in TimelineTrackHeaderComponentBulk.cpp.
juce::PopupMenu withAskSynthyItem(TimelineTrackHeaderComponent& header, juce::PopupMenu menu);

// Appends "Make a sound" for an audio track (greyed while nothing on it plays); picking it runs `chosen`. Defined in
// TimelineTrackHeaderComponentMenu.cpp.
void addMakeSoundItem(juce::PopupMenu& menu, const synth::Track* track, const juce::String& shortcut,
                      std::function<void()> chosen);

// Fixed per-TrackKind label. Never edited, never doc-driven beyond the kind itself. Kept as the
// fallback badge content for a headless build (no AppLookAndFeel) or one with no asset library —
// see getKindBadgeIcon()/paint().
inline juce::String kindBadgeText(synth::TrackKind kind) {
    switch (kind) {
    case synth::TrackKind::Midi:
        return "MIDI";
    case synth::TrackKind::Audio:
        return "AUD";
    case synth::TrackKind::Automation:
        return "Auto";
    case synth::TrackKind::Folder:
        return "Dir"; // a folder row paints its own glyph, never this badge
    }
    return {};
}

// Fixed per-TrackKind glyph. Automation has no dedicated colour-swatch analogue in the icon set
// beyond TrackAutomation itself, so the mapping is 1:1 with kindBadgeText's switch.
inline synth::theme::Icon kindBadgeIcon(synth::TrackKind kind) {
    switch (kind) {
    case synth::TrackKind::Midi:
        return synth::theme::Icon::TrackMidi;
    case synth::TrackKind::Audio:
        return synth::theme::Icon::TrackAudio;
    case synth::TrackKind::Automation:
        return synth::theme::Icon::TrackAutomation;
    case synth::TrackKind::Folder: // no badge: the row draws a folder glyph itself
        break;
    }
    return synth::theme::Icon::TrackMidi;
}

} // namespace synth::ui::detail
