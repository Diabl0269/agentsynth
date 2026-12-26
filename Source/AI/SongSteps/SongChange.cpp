#include "SongChange.h"

#include <algorithm>

namespace synth::songsteps {

namespace {

juce::String textOf(const juce::var& object, const char* key) { return object.getProperty(key, {}).toString(); }

juce::StringArray namesOf(const juce::var& object, const char* key) {
    juce::StringArray names;
    if (const auto* list = object.getProperty(key, {}).getArray())
        for (const auto& name : *list)
            if (const auto text = name.toString().trim(); text.isNotEmpty())
                names.add(text);
    return names;
}

// A count or a flag: the server sends the number of uses the plan cost, or true.
bool saysYes(const juce::var& value) {
    return value.isBool() ? (bool)value
                          : ((value.isInt() || value.isInt64() || value.isDouble()) && (double)value > 0.0);
}

SongChange::Parts partsOf(const juce::var& value) {
    return {namesOf(value, "notes"), namesOf(value, "sounds"), saysYes(value.getProperty("automation", {}))};
}

std::optional<SongChange::FromTo> fromToOf(const juce::var& value) {
    if (!value.isObject())
        return std::nullopt;
    SongChange::FromTo result{textOf(value, "from"), textOf(value, "to")};
    if (result.to.isEmpty())
        return std::nullopt;
    return result;
}

juce::String sectionsText(const juce::StringArray& names) {
    return "the " + joinNames(names) + (names.size() == 1 ? " section" : " sections");
}

juce::String capitalised(const juce::String& text) { return text.substring(0, 1).toUpperCase() + text.substring(1); }

juce::StringArray without(const juce::StringArray& names, const juce::StringArray& drop) {
    juce::StringArray result;
    for (const auto& name : names)
        if (!drop.contains(name))
            result.add(name);
    return result;
}

juce::StringArray both(const juce::StringArray& a, const juce::StringArray& b) {
    juce::StringArray result;
    for (const auto& name : a)
        if (b.contains(name))
            result.add(name);
    return result;
}

juce::String joinParts(const juce::StringArray& parts) { return capitalised(joinNames(parts)); }

juce::String tracksAndSections(const juce::StringArray& tracks, const juce::StringArray& sections) {
    juce::StringArray parts(tracks);
    if (!sections.isEmpty())
        parts.add(sectionsText(sections));
    return joinParts(parts);
}

juce::String changedText(const SongChange& change) {
    juce::StringArray parts;
    if (change.tempo)
        parts.add("tempo " + change.tempo->from + " to " + change.tempo->to + " BPM");
    if (change.key)
        parts.add("key " + change.key->from + " to " + change.key->to);
    if (!change.sectionsChanged.isEmpty())
        parts.add(sectionsText(change.sectionsChanged));
    return joinParts(parts);
}

juce::String redoText(const SongChange& change) {
    juce::StringArray parts;
    if (const auto notes = without(change.redone.notes, change.added); !notes.isEmpty())
        parts.add("the notes of " + joinNames(notes));
    if (const auto sounds = without(change.redone.sounds, change.added); !sounds.isEmpty())
        parts.add("the sound of " + joinNames(sounds));
    if (change.redone.automation)
        parts.add("the automation");
    return parts.size() == 2 ? capitalised(parts[0]) + ", and " + parts[1] : joinParts(parts);
}

juce::String keepText(const SongChange& change, bool redoesSomething) {
    if (!redoesSomething)
        return "Everything else";
    const auto whole = both(change.kept.notes, change.kept.sounds);
    const auto notesOnly = without(change.kept.notes, whole);
    const auto soundsOnly = without(change.kept.sounds, whole);
    const bool everySound = !change.kept.sounds.isEmpty() && without(change.redone.sounds, change.added).isEmpty();
    juce::String text = joinNames(whole);
    auto add = [&text](const juce::String& part) { text << (text.isEmpty() ? "" : ", and ") << part; };
    if (!notesOnly.isEmpty())
        add("the notes of " + joinNames(notesOnly));
    if (everySound)
        add("every sound");
    else if (!soundsOnly.isEmpty())
        add("the sound of " + joinNames(soundsOnly));
    return capitalised(text);
}

} // namespace

juce::String joinNames(const juce::StringArray& names) {
    if (names.size() < 2)
        return names.joinIntoString({});
    return names.joinIntoString(", ", 0, names.size() - 1) + " and " + names[names.size() - 1];
}

bool parseSongChange(const juce::String& dataJson, SongChange& out, juce::String& error) {
    const juce::var data = juce::JSON::parse(dataJson);
    if (!data.isObject()) {
        error = "The change was not readable.";
        return false;
    }
    SongChange change;
    change.changesNothing = saysYes(data.getProperty("changesNothing", {}));
    change.planCharged = saysYes(data.getProperty("planCharged", {}));
    if (change.changesNothing) {
        out = std::move(change);
        return true;
    }
    change.changeId = textOf(data, "changeId");
    if (change.changeId.isEmpty() || !parseSongPlan(data.getProperty("plan", {}), change.plan)) {
        error = "The change came without a way to make it.";
        return false;
    }
    // A price that cannot be read is never shown as free.
    const auto price = data.getProperty("price", {});
    const auto units = price.getProperty("units", {});
    if (!(units.isInt() || units.isInt64() || units.isDouble())) {
        error = "The change came without a price.";
        return false;
    }
    change.units = juce::jmax(0, (int)units);
    change.estimatedUsd = (double)price.getProperty("estimatedUsd", 0.0);
    change.removed = namesOf(data, "removed");
    change.added = namesOf(data, "added");
    change.redone = partsOf(data.getProperty("redone", {}));
    change.kept = partsOf(data.getProperty("kept", {}));
    const auto sections = data.getProperty("sections", {});
    change.sectionsRemoved = namesOf(sections, "removed");
    change.sectionsAdded = namesOf(sections, "added");
    change.sectionsChanged = namesOf(sections, "changed");
    change.tempo = fromToOf(data.getProperty("tempo", {}));
    change.key = fromToOf(data.getProperty("key", {}));
    if (const auto* steps = data.getProperty("steps", {}).getArray())
        for (const auto& s : *steps)
            change.steps.push_back({textOf(s, "id"), stepKindFromString(textOf(s, "kind")), textOf(s, "label")});
    out = std::move(change);
    return true;
}

std::vector<ChangeRow> changeRows(const SongChange& change) {
    std::vector<ChangeRow> rows;
    auto add = [&rows](const char* label, const juce::String& value) {
        if (value.isNotEmpty())
            rows.push_back({label, value});
    };
    const auto redo = redoText(change);
    add("Remove", tracksAndSections(change.removed, change.sectionsRemoved));
    add("Add", tracksAndSections(change.added, change.sectionsAdded));
    add("Change", changedText(change));
    add("Redo", redo);
    add("Keep", keepText(change, redo.isNotEmpty()));
    return rows;
}

juce::String changeButtonText(int units) {
    const auto dot = juce::String::fromUTF8(" \xC2\xB7 ");
    if (units <= 0)
        return "Change it" + dot + "Free";
    return "Change it" + dot + juce::String(units) + (units == 1 ? " more use" : " more uses");
}

juce::String usesShortText(int needed, int left) {
    return "This needs " + juce::String(needed) + " and you have " + juce::String(juce::jmax(0, left)) + " left.";
}

juce::String changesNothingText(const juce::String& request, const SongPlan& plan) {
    if (plan.bpm > 0 && (request.containsIgnoreCase("bpm") || request.containsIgnoreCase("tempo") ||
                         request.contains(juce::String(plan.bpm))))
        return "The song is already at " + juce::String(plan.bpm) + " BPM.";
    if (plan.key.isNotEmpty() && (request.containsWholeWordIgnoreCase("key") || request.containsIgnoreCase(plan.key)))
        return "The song is already in " + plan.key + ".";
    return "The song already is what you asked for.";
}

juce::String changeStepLabel(const StepInfo& step, const SongChange& change) {
    const auto name = step.id.fromFirstOccurrenceOf(":", false, false);
    if (step.id.startsWith("pattern:") && change.redone.notes.contains(name) && !change.added.contains(name))
        return "Rewriting " + name;
    if (step.id.startsWith("track:") && change.redone.sounds.contains(name) && !change.added.contains(name))
        return "Remaking the " + name + " sound";
    return step.label;
}

ChangeRefusal changeRefusal(int httpStatus, const juce::String& code, bool confirming) {
    if (code == "BUILD_NOT_FOUND")
        return {"This song can no longer be changed. Ask for a new one instead."};
    if (code == "CHANGE_NOT_FOUND")
        return {"This offer ran out. Ask again and I will work it out anew.", false, true};
    if (code == "CHANGE_IN_PROGRESS")
        return {"Another change is still being made. Try again when it is done.", confirming, !confirming};
    if (code == "CHANGE_ALREADY_CONFIRMED")
        return {"This change was already started."};
    if (code == "BUILD_SUPERSEDED")
        return {"This song was already changed. Try again on the newer one.", false, true};
    if (code == "QUOTA_EXCEEDED" || httpStatus == 402)
        return {"You do not have enough uses left for this. The song goes on as planned.", confirming, !confirming,
                true};
    if (httpStatus == 429)
        return {"Too many requests just now. Try again in a minute.", confirming, !confirming};
    if (httpStatus == 503)
        return {"The service is busy just now. Try again in a moment.", confirming, !confirming};
    if (confirming)
        return {"The change could not be started. The song goes on as planned.", false, true};
    return {"I could not work out this change. The song goes on as planned.", false, true};
}

} // namespace synth::songsteps
