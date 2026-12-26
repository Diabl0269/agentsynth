#include "CurveMarkerStyle.h"

namespace synth::ui {

namespace {
struct Entry {
    CurveMarkerStyle style;
    const char* saved;
    const char* label;
};
constexpr Entry kEntries[] = {{CurveMarkerStyle::dotAndLine, "dotAndLine", "Dot and line"},
                              {CurveMarkerStyle::dot, "dot", "Dot only"},
                              {CurveMarkerStyle::line, "line", "Line only"}};

CurveMarkerStyle current = CurveMarkerStyle::dotAndLine;

juce::ListenerList<CurveMarkerStyleListener>& listeners() {
    static juce::ListenerList<CurveMarkerStyleListener> list;
    return list;
}
} // namespace

CurveMarkerStyle curveMarkerStyle() { return current; }

void setCurveMarkerStyle(CurveMarkerStyle style) {
    if (current == style)
        return;
    current = style;
    listeners().call([](CurveMarkerStyleListener& l) { l.curveMarkerStyleChanged(); });
}

juce::String curveMarkerStyleToString(CurveMarkerStyle style) {
    for (const auto& entry : kEntries)
        if (entry.style == style)
            return entry.saved;
    return kEntries[0].saved;
}

CurveMarkerStyle curveMarkerStyleFromString(const juce::String& text) {
    for (const auto& entry : kEntries)
        if (text == entry.saved)
            return entry.style;
    return CurveMarkerStyle::dotAndLine;
}

void addCurveMarkerStyleItems(juce::PopupMenu& menu, juce::PropertiesFile* settings) {
    for (const auto& entry : kEntries)
        menu.addItem(entry.label, true, entry.style == current, [style = entry.style, settings] {
            setCurveMarkerStyle(style);
            if (settings != nullptr) {
                settings->setValue(kCurveMarkerStyleKey, curveMarkerStyleToString(style));
                settings->saveIfNeeded();
            }
        });
}

void addCurveMarkerStyleListener(CurveMarkerStyleListener* listener) { listeners().add(listener); }
void removeCurveMarkerStyleListener(CurveMarkerStyleListener* listener) { listeners().remove(listener); }

} // namespace synth::ui
