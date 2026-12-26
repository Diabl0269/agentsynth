#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

// How every curve editor draws its moving marker: one app-wide choice (docs/layout/animation.md). Every open editor
// follows a change at once. Message thread only.

namespace synth::ui {

enum class CurveMarkerStyle { dotAndLine, dot, line };

inline constexpr const char* kCurveMarkerStyleKey = "curveMarkerStyle";

CurveMarkerStyle curveMarkerStyle();
/** Applies `style` to every open editor. Does not save it. */
void setCurveMarkerStyle(CurveMarkerStyle style);
juce::String curveMarkerStyleToString(CurveMarkerStyle style);
CurveMarkerStyle curveMarkerStyleFromString(const juce::String& text);

/** Appends the "Dot and line / Dot only / Line only" items, the current one ticked. Picking one applies it and saves
 *  it in `settings` (which may be null, and must outlive the menu). */
void addCurveMarkerStyleItems(juce::PopupMenu& menu, juce::PropertiesFile* settings);

struct CurveMarkerStyleListener {
    virtual ~CurveMarkerStyleListener() = default;
    virtual void curveMarkerStyleChanged() = 0;
};
void addCurveMarkerStyleListener(CurveMarkerStyleListener* listener);
void removeCurveMarkerStyleListener(CurveMarkerStyleListener* listener);

} // namespace synth::ui
