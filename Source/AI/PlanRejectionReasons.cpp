#include "PlanRejectionReasons.h"

#include "UI/Macros/MacroCardComponent/MacroFaceGeometry.h"

namespace synth::planrejection {

// Concern: the engine's refusals as a person reads them. The engine writes its messages for the model that has to fix
// the plan: node ids, field names, "timelineOps[3] (placeClips)". Each rule below spots one family by the words that
// never vary in it. Constant sentences only: a sentence that quoted part of the message could carry an id with it.

namespace {

namespace says {
constexpr const char* loading = "the project is still loading";
constexpr const char* notHere = "that kind of change can't be made from here";
constexpr const char* module = "it named a module that isn't in this project";
constexpr const char* moduleType = "it asked for a kind of module this app doesn't have";
constexpr const char* mixedUp = "it mixed up two modules";
constexpr const char* setting = "it named a setting that module doesn't have";
constexpr const char* value = "it gave a setting a value it can't have";
constexpr const char* modulation = "it modulated a setting that can't be modulated";
constexpr const char* jack = "it used an input or output that module doesn't have";
constexpr const char* loop = "it connected a module to itself";
constexpr const char* tooMuch = "it asked for more changes than fit in one go";
constexpr const char* full = "the project has no room for that many tracks, clips or notes";
constexpr const char* track = "it named a track that isn't in this project";
constexpr const char* sameTracks = "more than one track has the name it used";
constexpr const char* trackExists = "a track with that name is already in this project";
constexpr const char* trackKind = "it put notes on a track that doesn't play notes";
constexpr const char* notes = "its notes or clips don't fit the timeline";
constexpr const char* automation = "its automation doesn't fit the timeline";
constexpr const char* section = "its song sections don't fit the timeline";
constexpr const char* tempoOrKey = "it gave a tempo or song key that can't be used";
constexpr const char* instrument = "it used an instrument or effect in a way that doesn't work";
constexpr const char* customModule = "the custom module it asked for can't be built";
constexpr const char* plugIn = "the controls of a plug-in cannot be put on the front of a card";
constexpr const char* quickControls = "the knobs it chose don't fit that sound as it is now";
constexpr const char* header = "that card header can't be set on that module as it is now";
constexpr const char* yours = "it tried to change something only you can change";
constexpr const char* nothing = "there was nothing in it to apply";
constexpr const char* unreadable = "the answer was not in a form the app can use";
constexpr const char* notBuilt = "part of it could not be built";
} // namespace says

struct Rule {
    const char* contains;
    const char* reason;
};

// First match wins, so a message that names two things lists the more telling one first.
constexpr Rule kRules[] = {
    // The app itself
    {"Still loading", says::loading},
    {"This build c", says::notHere},
    {"This build has no timeline", says::notHere},
    {"cannot be applied from here", says::notHere},
    {"cannot be checked in this build", says::notHere},
    {"suggestions must not contain", says::yours},
    {"only the app itself may create", says::yours},
    {"is internal to the app", says::yours},
    {"nothing to apply", says::nothing},
    {"nothing to place", says::nothing},
    {"nothing to import", says::nothing},
    {"nothing to write", says::nothing},
    // Knobs on a sound that is there
    {"controls of a plug-in", says::plugIn},
    {"\"quickControls\"", says::quickControls},
    {"could not be put on the card", says::quickControls},
    // A custom module's card header: the header panel's own reasons (no colon in these sentences)
    {macro_face::kNoKnobReason, "My knobs - add a knob of your own first"},
    {macro_face::kNoWaveReason, "Live wave - needs an audio output"},
    {"\"macroHeader\"", says::header},
    // The custom module
    {"\"module\"", says::customModule},
    {"custom module", says::customModule},
    // Limits. "exceeding the limit" also ends a name that is too long, which is no question of how much.
    {" characters, exceeding the limit", says::unreadable},
    {"in one batch", says::tooMuch},
    {"takes the batch past", says::tooMuch},
    {"most one set of timeline operations", says::tooMuch},
    {"past its limit of", says::full},
    {"already at its limit of", says::full},
    {"would exceed the limit of", says::full},
    {"exceeding the limit of", says::tooMuch},
    // Tracks
    {"already has a track with that name", says::trackExists},
    {"tracks have that name", says::sameTracks},
    {"which is not a MIDI track", says::trackKind},
    {"no MIDI track to clear", says::trackKind},
    {"Add it first with an addTrack op", says::track},
    {"but the timeline has ", says::track},
    {"could not resolve its target track", says::track},
    // Tempo, key and sections
    {" bpm", says::tempoOrKey},
    {"(setTempo)", says::tempoOrKey},
    {"(setSongKey)", says::tempoOrKey},
    {"(makeSection)", says::section},
    {"(placeSection)", says::section},
    // Modulations and cables
    {"cannot be modulated on", says::modulation},
    {"can be modulated on", says::modulation},
    {"names no destination", says::modulation},
    {"destParam", says::modulation},
    {"destPort", says::jack},
    {"sourcePort", says::jack},
    {"port index out of range", says::jack},
    {"self-cycle", says::loop},
    // Settings: before the modules, because a message about one often names the module too
    {"Unknown parameter", says::setting},
    {"does not have. Use one of that module's parameter ids", says::setting},
    {"Unrecognized choice", says::value},
    {"Choice index", says::value},
    {"Non-finite value for parameter", says::value},
    {"Invalid value for", says::value},
    {"instrumentParams", says::value},
    // Modules
    {"unknown source node id", says::module},
    {"unknown destination node id", says::module},
    {"defines no node ids", says::module},
    {"which no module in the current patch has", says::module},
    {"names no node after the patch applied", says::module},
    {"is not a node this response creates", says::module},
    {"names nothing", says::module},
    {"exactly one of \"nodeUuid\"", says::module},
    {"could not be found after its track", says::notBuilt},
    {"nknown module type", says::moduleType},
    {"Duplicate node id", says::mixedUp},
    {"is used twice", says::mixedUp},
    {"more than one module, so it names none", says::mixedUp},
    {"is already an instrumentId", says::mixedUp},
    {"already the id of a node", says::mixedUp},
    {"already exists in this patch as", says::mixedUp},
    // What a track plays
    {"(writeLane)", says::automation},
    {"Automation track", says::automation},
    {"(placeClips)", says::notes},
    {"(placeMidiClip)", says::notes},
    {"(clearRange)", says::notes},
    {"(addMarker)", says::notes},
    // Building
    {"could not build", says::notBuilt},
    {"could not create", says::notBuilt},
    {"could not be made, so nothing was applied", says::notBuilt},
    {"was not built", says::notBuilt},
    {"could not be applied", says::notBuilt},
    {"could not be put back", says::notBuilt},
    // The shape of the answer
    {"not an array", says::unreadable},
    {"must be an array", says::unreadable},
    {"not an object", says::unreadable},
    {"not a JSON object", says::unreadable},
    {"must be a JSON object", says::unreadable},
    {"dynamic object is null", says::unreadable},
    {"properties are both missing", says::unreadable},
    {"is missing 'id'", says::unreadable},
    {"is missing 'type'", says::unreadable},
    {"'id' must be", says::unreadable},
    {"'type' must be", says::unreadable},
    {"must be integers", says::unreadable},
    {"must be a non-negative integer id", says::unreadable},
    {"'removeModulations' entry", says::unreadable},
    {"asks for unknown operation", says::unreadable},
    {"naming the operation", says::unreadable},
    {"\"mode\" is", says::unreadable},
    {"(addTrack)", says::instrument},
    {"(addInstrumentTrack)", says::instrument},
};

} // namespace

juce::String plainReason(const juce::String& raw) {
    for (const auto& rule : kRules)
        if (raw.contains(rule.contains))
            return rule.reason;
    return kGeneric;
}

juce::StringArray plainReasons() {
    juce::StringArray all{kGeneric};
    for (const auto& rule : kRules)
        all.addIfNotAlreadyThere(rule.reason);
    return all;
}

juce::String couldNot(const juce::String& leadIn, const juce::String& raw) {
    return leadIn + ": " + plainReason(raw) + ".";
}

} // namespace synth::planrejection
