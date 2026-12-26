#pragma once

// LongFormula.h -- a made-up formula of about `length` characters: a sum of sines, the shape a program writes.
#include <juce_core/juce_core.h>

namespace synth::test {

/** At most `length` characters, and at most 60 fewer. `withW` puts w inside every sine, which makes it dear to work
 *  out; another `seed` makes another formula. */
inline juce::String longFormula(int length, bool withW = false, int seed = 1) {
    juce::Random random(seed);
    juce::String text;
    for (;;) {
        juce::String term;
        term << (text.isEmpty() ? "" : "+") << "0." << juce::String(random.nextInt(900) + 100).paddedLeft('0', 4)
             << "*sin(" << (random.nextInt(60) + 1) << "*pi*x-" << juce::String(random.nextFloat() * 6.0f, 2)
             << (withW ? "+3*w*sin(3*4)" : "") << ")";
        if (text.length() + term.length() > length)
            return text;
        text << term;
    }
}

/** One sum that turns into another along the table: `sum+w*(sum)`, about `length` characters in all. */
inline juce::String longMorphingFormula(int length, int seed = 1) {
    return longFormula(length / 2, false, seed) + "+w*(" + longFormula(length / 2 - 5, false, seed + 1) + ")";
}

} // namespace synth::test
