#pragma once

#include "AudioEngine/ModulationName.h"
#include <juce_graphics/juce_graphics.h>

namespace synth::ui {

// How a modulation's name gives up room: the target's module goes first ("Filter · "), then the source's module is cut
// at its end keeping its trailing number ("Sequ… 1"). The output is never cut. A tooltip keeps the whole sentence.
// `measure` answers a string's width in the font it is drawn in.

/** `module` cut to fit `room`, keeping a trailing instance number; the shortest form when nothing fits. */
template <typename Measure>
juce::String fitModuleName(const juce::String& module, float room, const Measure& measure) {
    if (measure(module) <= room)
        return module;
    int split = module.length();
    while (split > 0 && juce::CharacterFunctions::isDigit(module[split - 1]))
        --split;
    const bool numbered = split > 1 && split < module.length() && module[split - 1] == ' ';
    const auto head = numbered ? module.substring(0, split - 1) : module;
    const auto number = numbered ? module.substring(split - 1) : juce::String();
    const auto ellipsis = juce::String::fromUTF8("\xe2\x80\xa6");
    for (int keep = head.length() - 1; keep > 1; --keep) {
        const auto shown = head.substring(0, keep).trimEnd() + ellipsis + number;
        if (measure(shown) <= room)
            return shown;
    }
    return head.substring(0, 1) + ellipsis + number;
}

/** "Sequencer 1 · Mod" in `room`: the module gives way, the output stays. */
template <typename Measure>
juce::String fitSourceName(const juce::String& module, const juce::String& output, float room, const Measure& measure) {
    const auto tail = output.isEmpty() ? juce::String() : synth::modPartSeparator() + output;
    return fitModuleName(module, room - measure(tail), measure) + tail;
}

/** A modulator row's second line, "Mod → Filter · Cutoff" (no output: "→ Filter · Cutoff"); the target's module is
 *  dropped when the whole line does not fit. */
template <typename Measure>
juce::String fitTargetLine(const synth::ModulationName& name, float room, const Measure& measure) {
    const auto lead = name.output.isEmpty() ? synth::modArrow().trimStart() : name.output + synth::modArrow();
    const auto whole = lead + name.target();
    return measure(whole) <= room || name.targetParam.isEmpty() ? whole : lead + name.targetParam;
}

/** `text`'s width in `font`. */
inline float modTextWidth(const juce::Font& font, const juce::String& text) {
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(font, text, 0.0f, 0.0f);
    return glyphs.getBoundingBox(0, -1, true).getWidth();
}

} // namespace synth::ui
