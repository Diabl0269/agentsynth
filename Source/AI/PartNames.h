#pragma once

#include <juce_core/juce_core.h>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace synth::partnames {

/** "Filter 1" and "Filter 2" whenever two or more parts share one name. `all` is every part of the project as (key,
 *  name), in the order the canvas numbers its cards; the result holds the numbered name of each key in `wanted` whose
 *  name is shared, and nothing for a name that is the only one of its kind. Used by the edit-plan rows and the
 *  selection chips, so both name a card alike. */
inline std::map<juce::String, juce::String> numbered(const std::vector<std::pair<juce::String, juce::String>>& all,
                                                     const std::set<juce::String>& wanted) {
    std::map<juce::String, int> total, seen;
    for (const auto& part : all)
        ++total[part.second];
    std::map<juce::String, juce::String> names;
    for (const auto& [key, name] : all) {
        const int number = ++seen[name];
        if (total[name] > 1 && wanted.count(key) > 0)
            names[key] = name + " " + juce::String(number);
    }
    return names;
}

} // namespace synth::partnames
