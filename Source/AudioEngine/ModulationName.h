#pragma once

#include <juce_core/juce_core.h>

namespace synth {

// How a modulation is named on every surface (lane header, modulator row, popover, hover chip, readout, curve box,
// Mod Matrix, tooltips, accessible names): a dot joins a module and its part, an arrow means "moves"
// ("Sequencer 1 · Mod → Filter · Cutoff"). Beside moduleTitle(), and the only place these strings are built.
// Message thread only, like moduleTitle().

/** " · ", between a module and its output or parameter. */
inline juce::String modPartSeparator() { return juce::String::fromUTF8(" \xc2\xb7 "); }

/** " → ", between what modulates and what it moves. */
inline juce::String modArrow() { return juce::String::fromUTF8(" \xe2\x86\x92 "); }

/** `module` · `part`, or whichever of the two there is. */
inline juce::String modJoin(const juce::String& module, const juce::String& part) {
    if (module.isEmpty())
        return part;
    return part.isEmpty() ? module : module + modPartSeparator() + part;
}

/** The four parts of one modulation's name, and the forms surfaces show. */
struct ModulationName {
    juce::String sourceModule;
    juce::String output; // empty when the module is its own output
    juce::String targetModule;
    juce::String targetParam;

    /** "Sequencer · Mod" */
    juce::String source() const { return modJoin(sourceModule, output); }
    /** "Filter · Cutoff" */
    juce::String target() const { return modJoin(targetModule, targetParam); }
    /** "Sequencer · Mod → Filter · Cutoff" */
    juce::String arrow() const { return target().isEmpty() ? source() : source() + modArrow() + target(); }
    /** "Sequencer · Mod moves Filter · Cutoff" */
    juce::String sentence() const { return target().isEmpty() ? source() : source() + " moves " + target(); }
    /** "Sequencer Mod to Filter Cutoff", for a screen reader. */
    juce::String spoken() const {
        const auto words = [](const juce::String& a, const juce::String& b) {
            return a.isEmpty() ? b : (b.isEmpty() ? a : a + " " + b);
        };
        const auto to = words(targetModule, targetParam);
        return to.isEmpty() ? words(sourceModule, output) : words(sourceModule, output) + " to " + to;
    }
};

} // namespace synth
