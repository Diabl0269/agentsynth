// EQHints.cpp -- builds the EQ window's hint line and key list from the live bindings. Keys are shown as key caps
// (ShortcutHintText: Mac symbols on a Mac), the mouse gestures as words.

#include "EQHints.h"

#include "EQCurveComponent.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Chrome/ShortcutHint/ShortcutHintText.h"

namespace synth::ui {

namespace {

juce::String capFor(const ShortcutManager* shortcuts, const char* actionId) {
    return hint::formatKeyCapTextForPlatform(EQCurveComponent::bindingFor(shortcuts, actionId));
}

juce::String cap(int keyCode, int modifiers = juce::ModifierKeys::noModifiers) {
    return hint::formatKeyCapTextForPlatform(juce::KeyPress(keyCode, modifiers, 0));
}

juce::String optionClick() {
#if JUCE_MAC
    return juce::String(juce::CharPointer_UTF8("\xe2\x8c\xa5")) + "-click";
#else
    return "Alt-click";
#endif
}

// A bare modifier is no KeyPress (cap() gives nothing for it), so the wheel gesture names its own.
juce::String commandScroll() {
#if JUCE_MAC
    return juce::String(juce::CharPointer_UTF8("\xe2\x8c\x98")) + "+Scroll";
#else
    return "Ctrl+Scroll";
#endif
}

// The shared fine chord (point editors) is fixed, so it is named whatever is rebound.
juce::String fineChord() {
    const auto left =
        cap(juce::KeyPress::leftKey, juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier);
#if JUCE_MAC
    return left.dropLastCharacters(1) + " arrows";
#else
    return left.upToLastOccurrenceOf("Left", false, false) + "arrows";
#endif
}

EqKeyRow keyRow(const ShortcutManager* shortcuts, const char* action, std::initializer_list<const char*> ids) {
    EqKeyRow row{action, {}};
    for (const char* id : ids)
        if (const auto text = capFor(shortcuts, id); text.isNotEmpty())
            row.keys.add(text);
    return row;
}

// Shift on top of a select key grows the pick.
EqKeyRow extendRow(const ShortcutManager* shortcuts) {
    EqKeyRow row{"Extend the pick", {}};
    for (const char* id : {"eqSelectPrev", "eqSelectNext"}) {
        const auto key = EQCurveComponent::bindingFor(shortcuts, id);
        if (!key.isValid() || key.getModifiers().isShiftDown())
            continue;
        row.keys.add(hint::formatKeyCapTextForPlatform(
            juce::KeyPress(key.getKeyCode(), key.getModifiers().withFlags(juce::ModifierKeys::shiftModifier), 0)));
    }
    return row;
}

void addKeyed(EqHint& line, const ShortcutManager* shortcuts, const char* actionId, const char* what) {
    if (const auto key = capFor(shortcuts, actionId); key.isNotEmpty())
        line.parts.push_back({key, what});
}

} // namespace

juce::String EqHint::spoken() const {
    juce::StringArray words;
    for (const auto& part : parts)
        words.add(part.spoken());
    const auto line = words.joinIntoString(". ");
    return lead.isEmpty() ? line : lead + ": " + line;
}

EqHint makeEqHint(const std::vector<int>& selected, int cursor, const ShortcutManager* shortcuts) {
    EqHint line;
    if (selected.empty() || cursor < 0) {
        line.parts = {{{}, "Double-click adds or removes"}, {{}, "Drag a box to select several"}};
        addKeyed(line, shortcuts, "eqAddBand", "adds a band");
    } else if (selected.size() == 1) {
        line.lead = "Band " + juce::String(cursor + 1);
        line.parts = {{{}, "Drag moves"}, {{}, "Scroll changes width"}, {{}, "Right-click for type"}};
        addKeyed(line, shortcuts, "eqSolo", "solos");
        addKeyed(line, shortcuts, "eqRemoveBand", "removes");
    } else {
        line.lead = juce::String((int)selected.size()) + " bands";
        line.parts = {{{}, "Drag moves them"}, {{}, "Shift-click adds or drops one"}};
        addKeyed(line, shortcuts, "eqSolo", "solos them");
        addKeyed(line, shortcuts, "eqRemoveBand", "removes");
    }
    return line;
}

std::vector<EqKeySection> makeEqKeyList(const ShortcutManager* shortcuts) {
    EqKeySection mouse{"Mouse",
                       {{"Add or remove a band", {"Double-click"}},
                        {"Move", {"Drag"}},
                        {"Change width", {"Scroll"}},
                        {"Pick several", {"Drag a box"}},
                        {"Pick or drop one", {"Shift-click"}},
                        {"Band type", {"Right-click"}},
                        {"Solo", {optionClick()}},
                        {"Zoom", {commandScroll()}}}};
    EqKeySection keys{"Keyboard",
                      {keyRow(shortcuts, "Pick a band", {"eqSelectPrev", "eqSelectNext"}),
                       extendRow(shortcuts),
                       {"Pick all", {cap('a', juce::ModifierKeys::commandModifier)}},
                       keyRow(shortcuts, "Move frequency", {"eqMoveLeft", "eqMoveRight"}),
                       keyRow(shortcuts, "Move gain", {"eqMoveUp", "eqMoveDown"}),
                       {"Move finely", {fineChord()}},
                       keyRow(shortcuts, "Change width", {"eqWidthUp", "eqWidthDown"}),
                       keyRow(shortcuts, "Solo", {"eqSolo"}),
                       keyRow(shortcuts, "Band type", {"eqTypeMenu"}),
                       keyRow(shortcuts, "Add a band", {"eqAddBand"}),
                       keyRow(shortcuts, "Duplicate", {"eqDuplicateBand"}),
                       keyRow(shortcuts, "Remove", {"eqRemoveBand"}),
                       {"Switch on or off", {cap(juce::KeyPress::returnKey)}},
                       {"End a solo", {cap(juce::KeyPress::escapeKey)}},
                       keyRow(shortcuts, "Zoom in or out", {"zoomInHorizontal", "zoomOutHorizontal"}),
                       keyRow(shortcuts, "Show all", {"pointEditorZoomFit"}),
                       keyRow(shortcuts, "Previous or next EQ", {"allEqsPrevious", "allEqsNext"})}};
    EqKeySection compare{"Clash labels",
                         {{"Add a band there", {cap(juce::KeyPress::returnKey)}},
                          {"Next or previous", {cap(juce::KeyPress::leftKey), cap(juce::KeyPress::rightKey)}}}};
    return {mouse, keys, compare};
}

} // namespace synth::ui
