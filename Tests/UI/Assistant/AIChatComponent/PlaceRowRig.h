#pragma once

// PlaceRowRig.h -- what the tests of the Place row share: a drum part as an edit plan, the music of a track as text,
// the row of the newest card, and picking on it with the arrow keys.

#include "AIChatComponentTestFixture.h"
#include "UI/Assistant/AIChatComponent/PlaceRow.h"
#include "UserSettings.h"

namespace place_row_rig {

inline juce::String drumPlan(int startBeat, int beats, int pitch, bool newTrack = true,
                             const juce::String& name = "Drums") {
    juce::String ops;
    if (newTrack)
        ops << R"({"op":"addInstrumentTrack","name":")" << name << R"(","instrument":"Drum Kit"},)";
    ops << R"({"op":"placeClips","track":")" << name << R"(","clips":[{"startBeat":)" << startBeat
        << R"(,"lengthBeats":)" << beats << R"(,"notes":[{"startBeat":0,"lengthBeats":1,"pitch":)" << pitch
        << R"(,"velocity":100}]}]})";
    return R"({"timelineOps":[)" + ops + "]}";
}

// "start:pitch" of each clip, in order of start.
inline juce::String musicOf(const synth::TimelineDoc& doc, const juce::String& name) {
    for (const auto& track : doc.getTracks()) {
        if (track.name != name)
            continue;
        std::vector<std::pair<double, int>> clips;
        for (const auto& c : track.clips)
            clips.emplace_back(c.startBeat, c.notes.empty() ? -1 : c.notes.front().pitch);
        std::sort(clips.begin(), clips.end());
        juce::StringArray parts;
        for (const auto& [start, pitch] : clips)
            parts.add(juce::String((int)start) + ":" + juce::String(pitch));
        return parts.joinIntoString(" ");
    }
    return "no track";
}

template <typename T>
std::vector<T*> allOf(juce::Component& root) {
    std::vector<T*> found;
    std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
        for (auto* child : c.getChildren()) {
            if (auto* hit = dynamic_cast<T*>(child))
                found.push_back(hit);
            walk(*child);
        }
    };
    walk(root);
    return found;
}

inline synth::PlaceRow* lastRow(synth::AIChatComponent& chat) {
    const auto rows = allOf<synth::PlaceRow>(chat);
    return rows.empty() ? nullptr : rows.back();
}

inline bool asks(synth::AIChatComponent& chat) {
    auto* row = lastRow(chat);
    return row != nullptr && row->isShown() && row->getWantsKeyboardFocus();
}

inline void pickByKeys(synth::PlaceRow& row, int rights) {
    for (int i = 0; i < std::abs(rights); ++i)
        row.keyPressed(juce::KeyPress(rights > 0 ? juce::KeyPress::rightKey : juce::KeyPress::leftKey));
}

inline void setAutoApply(juce::ApplicationProperties& props, bool on) {
    if (on)
        props.getUserSettings()->setValue(synth::kApplyPlansByThemselvesSettingKey, true);
    else
        props.getUserSettings()->removeValue(synth::kApplyPlansByThemselvesSettingKey);
}

} // namespace place_row_rig
