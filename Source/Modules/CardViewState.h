#pragma once

#include "Modules/Sequencer/SequencerLanes.h"
#include <iterator>
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace synth {

/** A sound a dropped snippet was saved with but did not bring along: the file's name only, never a path. `slot` is the
 *  Drum Kit pad it belonged to, or -1 for the module's own sample, instrument or wavetable. */
struct SavedSound {
    juce::String name;
    int slot = -1;
};

inline constexpr int kMaxSavedSounds = 64;
inline constexpr int kMaxSavedSoundSlot = 31;

/** `name` as a bare file name: no folders, no leading dot, at most 128 characters (the extension is kept). */
inline juce::String safeSoundName(const juce::String& name) {
    auto safe = juce::File::createLegalFileName(name.trim());
    while (safe.startsWithChar('.'))
        safe = safe.substring(1);
    if (safe.length() <= 128)
        return safe.trim();
    const auto extension =
        safe.contains(".") ? safe.fromLastOccurrenceOf(".", true, false).substring(0, 16) : juce::String();
    return safe.substring(0, 128 - extension.length()).trim() + extension;
}

inline juce::var savedSoundsToVar(const std::vector<SavedSound>& sounds) {
    juce::Array<juce::var> list;
    for (const auto& sound : sounds) {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("name", sound.name);
        obj->setProperty("slot", sound.slot);
        list.add(juce::var(obj));
    }
    return list;
}

/** Lenient: an entry with no usable name is skipped, and no more than kMaxSavedSounds are read. */
inline std::vector<SavedSound> savedSoundsFromVar(const juce::var& v) {
    std::vector<SavedSound> out;
    if (const auto* list = v.getArray())
        for (const auto& item : *list) {
            const auto name = safeSoundName(item.getProperty("name", {}).toString());
            if (name.isNotEmpty() && (int)out.size() < kMaxSavedSounds)
                out.push_back({name, juce::jlimit(-1, kMaxSavedSoundSlot, (int)item.getProperty("slot", -1))});
        }
    return out;
}

/** Which optional panels a module card has open: its scope, its filter response curve and that
 *  curve's spectrum backdrop. Presentation only -- it never reaches the audio thread -- so it lives
 *  on the module (which outlives its card, and so survives a card rebuild) and is saved as the
 *  node's own `"cardView"` key, separate from `"state"` (which each module type owns the shape of).
 *
 *  Absent means the card's built-in defaults: scope closed, the Filter's response picture shown. The response and
 *  spectrum defaults are per card (the spectrum is off on a Filter, on on a Parametric EQ), so they are tri-state:
 *  unset follows that default, and a project that closed the picture keeps it closed.
 *  Message thread only. */
struct CardViewState {
    bool showScope = false;
    /** The Filter's response picture: unset follows the card (shown), false is a picture the user hid. */
    std::optional<bool> showResponse;
    std::optional<bool> showSpectrum;
    /** The morph map of the Filter's Custom type and the LFO's Custom shape: unset follows the card default, shown
     *  from two shapes up. */
    std::optional<bool> showMorphMap;
    /** Whether this module's morph map is an exact square (its plot as wide as it is tall): unset follows the app-wide
     *  default, a value here beats it for this module only. */
    std::optional<bool> squareMap;
    /** The Filter's Custom curve view (the shape under the morph cursor): unset follows the card default, shown from
     *  two shapes up. */
    std::optional<bool> showCurveView;
    /** The dashed line of what plays, behind the curve of an edited shape (the Filter's and the LFO's Custom). */
    bool showBlendLine = false;
    /** Not a panel: the core pack sound ("core/flute") this module stands in for until the pack is installed. It rides
     *  here because this is the module's one saved non-parameter field that is neither a file nor model input. */
    juce::String pendingSound;
    /** The sequencer step grid's shown lanes, one SequencerLane bit each; unset follows the card default
     *  (kDefaultSequencerLanes). */
    std::optional<std::uint16_t> stepGridLanes;
    /** The Drum Sequencer's shown lanes, bit i for kDrumLaneIds[i]; unset shows none. */
    std::optional<std::uint8_t> drumLanes;
    static constexpr const char* kDrumLaneIds[] = {"loudness", "chance", "repeat", "nudge", "condition"};
    /** Not a panel: the Filter cutoff knob's Snap to notes, "notes" or "key"; empty is Free. */
    juce::String cutoffSnap;
    /** Not a panel: the sounds a snippet was saved with but did not bring, which the card names while the place each
     *  one belongs to is still empty. */
    std::vector<SavedSound> savedWith;

    /** Whether the Filter's response picture is shown: unset follows the card, which shows it. */
    bool responseShown() const noexcept { return showResponse.value_or(true); }

    bool isDefault() const noexcept {
        return !showScope && !showResponse.has_value() && !showSpectrum.has_value() && !showMorphMap.has_value() &&
               !squareMap.has_value() && !showCurveView.has_value() && !showBlendLine && pendingSound.isEmpty() &&
               !stepGridLanes.has_value() && !drumLanes.has_value() && cutoffSnap.isEmpty() && savedWith.empty();
    }

    /** A void var when everything is at its default, so an untouched card adds no JSON. */
    juce::var toVar() const {
        if (isDefault())
            return {};
        auto* obj = new juce::DynamicObject();
        if (showScope)
            obj->setProperty("scope", true);
        if (showResponse.has_value())
            obj->setProperty("response", *showResponse);
        if (showSpectrum.has_value())
            obj->setProperty("spectrum", *showSpectrum);
        if (showMorphMap.has_value())
            obj->setProperty("morphMap", *showMorphMap);
        if (squareMap.has_value())
            obj->setProperty("squareMap", *squareMap);
        if (showCurveView.has_value())
            obj->setProperty("curveView", *showCurveView);
        if (showBlendLine)
            obj->setProperty("blendLine", true);
        if (pendingSound.isNotEmpty())
            obj->setProperty("pendingSound", pendingSound);
        if (stepGridLanes.has_value()) {
            juce::Array<juce::var> lanes;
            for (int i = 0; i < kSequencerLaneCount; ++i)
                if ((*stepGridLanes & sequencerLaneBit((SequencerLane)i)) != 0)
                    lanes.add(sequencerLaneId((SequencerLane)i));
            obj->setProperty("lanes", lanes);
        }
        if (drumLanes.has_value()) {
            juce::Array<juce::var> lanes;
            for (int i = 0; i < (int)std::size(kDrumLaneIds); ++i)
                if ((*drumLanes & (1 << i)) != 0)
                    lanes.add(kDrumLaneIds[i]);
            obj->setProperty("drumLanes", lanes);
        }
        if (cutoffSnap.isNotEmpty())
            obj->setProperty("cutoffSnap", cutoffSnap);
        if (!savedWith.empty())
            obj->setProperty("savedWith", savedSoundsToVar(savedWith));
        return juce::var(obj);
    }

    /** Lenient on purpose: this is presentation state, so a value of the wrong type is skipped rather
     *  than refusing the project. Anything that is not an object reads as the defaults. */
    static CardViewState fromVar(const juce::var& v) {
        CardViewState out;
        if (auto* obj = v.getDynamicObject()) {
            const auto scope = obj->getProperty("scope");
            const auto response = obj->getProperty("response");
            const auto spectrum = obj->getProperty("spectrum");
            out.showScope = scope.isBool() && static_cast<bool>(scope);
            if (response.isBool())
                out.showResponse = static_cast<bool>(response);
            if (spectrum.isBool())
                out.showSpectrum = static_cast<bool>(spectrum);
            const auto morphMap = obj->getProperty("morphMap");
            if (morphMap.isBool())
                out.showMorphMap = static_cast<bool>(morphMap);
            const auto squareMap = obj->getProperty("squareMap");
            if (squareMap.isBool())
                out.squareMap = static_cast<bool>(squareMap);
            const auto curveView = obj->getProperty("curveView");
            if (curveView.isBool())
                out.showCurveView = static_cast<bool>(curveView);
            const auto blendLine = obj->getProperty("blendLine");
            out.showBlendLine = blendLine.isBool() && static_cast<bool>(blendLine);
            out.pendingSound = obj->getProperty("pendingSound").toString();
            if (const auto* lanes = obj->getProperty("lanes").getArray()) {
                std::uint16_t mask = 0;
                for (const auto& lane : *lanes)
                    if (const auto id = sequencerLaneFromId(lane.toString()))
                        mask = (std::uint16_t)(mask | sequencerLaneBit(*id));
                out.stepGridLanes = mask;
            }
            if (const auto* lanes = obj->getProperty("drumLanes").getArray()) {
                int mask = 0;
                for (int i = 0; i < (int)std::size(kDrumLaneIds); ++i)
                    if (lanes->contains(kDrumLaneIds[i]))
                        mask |= 1 << i;
                out.drumLanes = (std::uint8_t)mask;
            }
            if (const auto snap = obj->getProperty("cutoffSnap").toString(); snap == "notes" || snap == "key")
                out.cutoffSnap = snap;
            out.savedWith = savedSoundsFromVar(obj->getProperty("savedWith"));
        }
        return out;
    }
};

} // namespace synth
