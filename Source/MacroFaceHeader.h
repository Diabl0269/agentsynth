#pragma once

// MacroFaceHeader.h -- how a folded custom module's title strip looks: an icon before the name, the name's size and
// what stands between the input and the output jacks. Every default is today's plain header, so a project saved
// before these existed opens as it was. docs/macros/custom-module-design.md#the-header.

#include <juce_core/juce_core.h>

namespace synth {

struct MacroFaceHeader {
    enum class Icon { None, Wave, Bolt, Star };
    enum class Title { Small, Normal, Large };
    /** Between the port names: nothing, the macro's own first knobs, or the first audio output drawn live. */
    enum class Between { Empty, Knobs, Wave };

    Icon icon = Icon::None;
    Title title = Title::Normal;
    Between between = Between::Empty;

    bool operator==(const MacroFaceHeader&) const noexcept = default;

    /** The saved words of each field, in the order of its enum. */
    static const juce::StringArray& iconWords();
    static const juce::StringArray& titleWords();
    static const juce::StringArray& betweenWords();

    /** Only the fields that are not the default. */
    juce::var toVar() const;
    /** Anything missing or unknown reads as its default: a header never costs a macro its face. */
    static MacroFaceHeader fromVar(const juce::var& v);
};

} // namespace synth
