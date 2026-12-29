#include "DrumSequencerBank.h"
#include "Timeline/TimelineDoc/ClipVar.h"
#include <algorithm>
#include <cmath>

namespace synth {

namespace {

constexpr double kShortestPattern = 1.0 / 32.0; // beats

Clip emptyPatternClip() {
    Clip clip;
    clip.id = ClipId{1};
    clip.lengthBeats = kDrumSequencerBeatsPerBar;
    return clip;
}

float unitFrom(const juce::var& value, float fallback) {
    if (!value.isDouble() && !value.isInt() && !value.isInt64())
        return fallback;
    const double number = static_cast<double>(value);
    return std::isfinite(number) ? static_cast<float>(std::clamp(number, 0.0, 1.0)) : fallback;
}

juce::var patternToVar(const DrumSequencerPattern& pattern) {
    auto* object = new juce::DynamicObject();
    object->setProperty("clip", clipToVar(pattern.clip));
    juce::Array<juce::var> drums;
    for (const auto& [pitch, amounts] : pattern.drums) {
        auto* drum = new juce::DynamicObject();
        drum->setProperty("pitch", pitch);
        drum->setProperty("density", amounts.density);
        drum->setProperty("chance", amounts.chance);
        drums.add(juce::var(drum));
    }
    if (!drums.isEmpty())
        object->setProperty("drums", drums);
    return juce::var(object);
}

DrumSequencerPattern patternFromVar(const juce::var& value) {
    DrumSequencerPattern pattern;
    pattern.clip = emptyPatternClip();
    auto clip = clipFromVar(value.getProperty("clip", {}));
    if (!clip)
        return pattern;
    if (auto usable = clipAsDrumPattern(std::move(*clip)))
        pattern.clip = std::move(*usable);
    if (const auto* drums = value.getProperty("drums", {}).getArray())
        for (const auto& drum : *drums) {
            const int pitch = static_cast<int>(drum.getProperty("pitch", -1));
            if (pitch >= 0 && pitch < 128)
                pattern.drums[pitch] = {unitFrom(drum.getProperty("density", {}), 0.5f),
                                        unitFrom(drum.getProperty("chance", {}), 1.0f)};
        }
    return pattern;
}

} // namespace

DrumAmounts DrumSequencerPattern::amountsFor(int pitch) const {
    const auto found = drums.find(pitch);
    return found != drums.end() ? found->second : DrumAmounts{};
}

std::optional<Clip> clipAsDrumPattern(Clip clip) {
    clip.id = ClipId{1};
    clip.linkGroup = 0;
    clip.startBeat = 0.0;
    clip.muted = false;
    clip.assetRef = {};
    clip.stretchOrigin.reset();
    clip.humTake.reset();
    if (!std::isfinite(clip.lengthBeats) || clip.lengthBeats <= 0.0)
        return std::nullopt;
    // At least 256 sixteenths fit whatever grid is on screen, so changing the view never cuts a pattern short.
    const double longest = kMaxDrumSequencerSteps * std::max(0.25, clip.stepBeats(kDrumSequencerBeatsPerBar));
    clip.lengthBeats = std::clamp(clip.lengthBeats, kShortestPattern, longest);
    makeNotesStorable(clip);
    // Through the project's own loader: it sorts the notes and refuses what a saved project could not bring back.
    return clipFromVar(clipToVar(clip));
}

DrumSequencerBank DrumSequencerBank::empty(std::uint32_t seed) {
    DrumSequencerBank bank;
    bank.seed = seed;
    for (auto& pattern : bank.patterns)
        pattern.clip = emptyPatternClip();
    return bank;
}

juce::var DrumSequencerBank::toVar() const {
    juce::Array<juce::var> list;
    for (const auto& pattern : patterns)
        list.add(patternToVar(pattern));
    auto* object = new juce::DynamicObject();
    object->setProperty("seed", static_cast<juce::int64>(seed));
    object->setProperty("patterns", list);
    return juce::var(object);
}

DrumSequencerBank DrumSequencerBank::fromVar(const juce::var& state, std::uint32_t fallbackSeed) {
    auto bank = empty(fallbackSeed);
    const auto seed = state.getProperty("seed", {});
    if (seed.isInt() || seed.isInt64())
        bank.seed = static_cast<std::uint32_t>(static_cast<juce::int64>(seed));
    if (const auto* list = state.getProperty("patterns", {}).getArray())
        for (int i = 0; i < std::min(kDrumSequencerPatterns, list->size()); ++i)
            bank.patterns[static_cast<std::size_t>(i)] = patternFromVar(list->getReference(i));
    return bank;
}

DrumSequencerTable makeDrumSequencerTable(const DrumSequencerPattern& pattern,
                                          std::shared_ptr<const DrumCandidates> candidates) {
    DrumSequencerTable table;
    table.candidates =
        candidates != nullptr
            ? std::move(candidates)
            : std::make_shared<const DrumCandidates>(buildDrumCandidates(pattern.clip, kDrumSequencerBeatsPerBar));
    for (const auto& [pitch, amounts] : pattern.drums)
        if (pitch >= 0 && pitch < 128)
            table.drums[static_cast<std::size_t>(pitch)] = amounts;
    return table;
}

} // namespace synth
