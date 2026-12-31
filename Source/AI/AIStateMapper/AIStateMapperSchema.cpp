// AIStateMapper — AI-facing schema generation.
//
// getPatchSchema/getPatchSchemaWithTimelineOps build the structured-
// output contracts providers are constrained to, generated from the module factory itself so the
// schema can't silently drift from what createModule actually accepts. The class itself is
// declared in AIStateMapper.h.

#include "AIStateMapper.h"

#include "AI/MacroHeaderEdit.h"
#include "AI/ProjectSounds.h"
#include "AI/QuickControls.h"
#include "AIStateMapperInternal.h"

#include "../generated/PatchEnvelopeSchema.g.h"
#include "../generated/ProjectGenerate.g.h"

#include <map>
#include <set>

namespace synth {

namespace {

// The module types the model may emit, taken from the factory itself rather than a hand-kept
// list. The previous literal had silently drifted: "Voice Mixer" existed in the factory but was
// absent from the schema, so a constrained decoder could never produce one.
juce::Array<juce::var> authorableModuleTypeEnum() {
    juce::Array<juce::var> types;
    for (const auto& name : AIStateMapper::authorableModuleTypes())
        types.add(name);
    return types;
}

// Choice parameters, keyed by parameter id, gathered across every authorable module.
//
// This is what closes the gap that dominates rejections on smaller models: `params` used to be
// an unconstrained {"type":"object"}, so nothing stopped a model writing "waveform":"White
// Noise". Emitting the real enum makes the decoder itself unable to produce an illegal choice.
//
// Ids are shared across modules only when they mean the same thing; if two modules ever declare
// the same id with *different* option lists, constraining it globally would forbid values that
// are legal for one of them, so such an id is deliberately left unconstrained (and
// SchemaChoiceParamIdsAreUnambiguous fails, to make the collision a decision rather than a
// silent loss of enforcement).
juce::var choiceParamProperties() {
    std::map<juce::String, juce::StringArray> byParamId;
    std::set<juce::String> ambiguous;

    for (const auto& entry : detail::moduleFactory()) {
        if (detail::isInternalOnlyModule(entry.first))
            continue;
        auto processor = entry.second();
        if (!processor)
            continue;

        for (auto* param : processor->getParameters()) {
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(param);
                choice != nullptr && !detail::isUnexposedParam(*processor, choice->paramID)) {
                auto existing = byParamId.find(choice->paramID);
                if (existing == byParamId.end())
                    byParamId[choice->paramID] = choice->choices;
                else if (existing->second != choice->choices)
                    ambiguous.insert(choice->paramID);
            }
        }
    }

    juce::DynamicObject::Ptr properties = new juce::DynamicObject();
    for (const auto& [paramId, choices] : byParamId) {
        if (ambiguous.count(paramId) > 0)
            continue;

        juce::Array<juce::var> options;
        for (const auto& option : choices)
            options.add(option);

        juce::DynamicObject::Ptr definition = new juce::DynamicObject();
        definition->setProperty("type", "string");
        definition->setProperty("enum", juce::var(options));
        properties->setProperty(paramId, juce::var(definition.get()));
    }
    return juce::var(properties.get());
}

// The `params` schema of one module: exactly the parameters the model is shown (modelVisibleParam), a choice with its
// own option list, everything else a number, and no other key.
juce::var closedParamsFor(juce::AudioProcessor& processor) {
    juce::DynamicObject::Ptr properties = new juce::DynamicObject();
    for (auto* param : processor.getParameters()) {
        auto* ranged = detail::modelVisibleParam(processor, param);
        if (ranged == nullptr)
            continue;
        juce::DynamicObject::Ptr definition = new juce::DynamicObject();
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(ranged)) {
            juce::Array<juce::var> options;
            for (const auto& option : choice->choices)
                options.add(option);
            definition->setProperty("type", "string");
            definition->setProperty("enum", juce::var(options));
        } else {
            definition->setProperty("type", "number");
        }
        properties->setProperty(ranged->paramID, juce::var(definition.get()));
    }
    juce::DynamicObject::Ptr params = new juce::DynamicObject();
    params->setProperty("type", "object");
    params->setProperty("properties", juce::var(properties.get()));
    params->setProperty("additionalProperties", false);
    return juce::var(params.get());
}

// Live node ids start at 900000 and a plan must be able to name them, so the integer bound sits far above them.
constexpr int kMaxPlanInteger = 100000000;

// Ollama's grammar leaves an integer's digit count and a string's length open, so a small model can fall into a
// runaway ("nodeId": 1000000000000000000 ... digits until the timeout). Walks a local-only schema and gives every
// integer without bounds a +-kMaxPlanInteger range and every free string (no enum, not a base64 blob) a 256-character
// cap, so the decoder cannot produce either.
void boundRunawayValues(juce::var& node, const juce::String& key = {}) {
    if (auto* object = node.getDynamicObject()) {
        const auto type = object->getProperty("type").toString();
        if (type == "integer") {
            if (!object->hasProperty("minimum"))
                object->setProperty("minimum", -kMaxPlanInteger);
            if (!object->hasProperty("maximum"))
                object->setProperty("maximum", kMaxPlanInteger);
        } else if (type == "string" && !object->hasProperty("enum") && !object->hasProperty("maxLength") &&
                   key != "midBase64") {
            object->setProperty("maxLength", 256);
        }
        for (const auto& entry : object->getProperties()) {
            auto child = entry.value;
            boundRunawayValues(child, entry.name.toString());
        }
    } else if (auto* array = node.getArray()) {
        for (auto& item : *array)
            boundRunawayValues(item, key);
    }
}

} // namespace

juce::var AIStateMapper::getPatchSchema() {
    // Reserved fields are DELIBERATELY absent from this schema: "schemaVersion", node "uuid" and
    // the root "timeline" key. This document is the output contract handed to the provider as
    // `format` — every property in it is an invitation to emit that property, and all three are
    // ours to write, never the model's (uuid is identity, timeline is refused outright by
    // validatePatch). Pinned by AIStateMapperTest.SchemaOmitsReservedFields.
    //
    // The envelope (property names, required/optional shape) is generated from synth-platform's
    // Zod source (packages/contracts/src/patch.ts's PatchSchema) — see
    // Source/AI/generated/PatchEnvelopeSchema.g.h's header comment for the regen/vendor flow.
    // Two things it can't carry, layered on here instead: the "type" enum and the
    // per-choice-parameter enums inside "params", both sourced from THIS build's live module
    // registry (moduleFactory), which synth-platform has no way to see.
    juce::var schema = juce::JSON::parse(juce::String(synth::generated::kPatchEnvelopeSchemaJson));
    jassert(!schema.isVoid());

    auto* properties = schema.getDynamicObject()->getProperty("properties").getDynamicObject();
    jassert(properties != nullptr);
    auto* nodeItems = properties->getProperty("nodes").getDynamicObject()->getProperty("items").getDynamicObject();
    jassert(nodeItems != nullptr);
    auto* nodeProperties = nodeItems->getProperty("properties").getDynamicObject();
    jassert(nodeProperties != nullptr);

    auto* typeDef = nodeProperties->getProperty("type").getDynamicObject();
    jassert(typeDef != nullptr);
    typeDef->setProperty("enum", juce::var(authorableModuleTypeEnum()));

    // `additionalProperties` stays open (true, from the generated envelope) on purpose: only
    // choice parameters can be enumerated, and numeric ones (cutoff, rateHz, …) must still be
    // expressible.
    auto* paramsDef = nodeProperties->getProperty("params").getDynamicObject();
    jassert(paramsDef != nullptr);
    paramsDef->setProperty("properties", choiceParamProperties());

    // Note: there is deliberately no "parameterChoices" property here. It used to be carried in
    // this schema "for AI reference", but this schema is the *output* contract handed to the
    // provider as `format` — every property in it is something the model is invited to emit, not
    // documentation it can read. The choice lists now do their real work as enums inside
    // node.params (above), and remain human-readable in the system prompt via getModuleSchema().
    return schema;
}

namespace {
// One permissive op shape, used by getPatchSchemaWithTimelineOps — this is a grammar, not a
// validator; TimelineOps::validate is still the real gate. Field names/types mirror TimelineOps.cpp's readers exactly.
// "track" is `{"type": "string"}`, not `{}` ("anything goes"): an empty-schema subschema is a confirmed Ollama
// grammar-compiler bug that mangles output into garbage instead of passing the value
// through unconstrained (same defect class documented in synth-platform's
// packages/inference/src/index.ts for the sibling `params` shape; `params` in getPatchSchema()
// above never hit this because its `additionalProperties: true` is a JSON Schema *boolean*, not
// `{}`). The natural fix would be `"oneOf": [string, {"index": integer}]` to match
// resolveTrack() (TimelineOps.cpp:210-256) exactly, but llama.cpp's grammar compiler (which
// Ollama's structured output sits on) handles anyOf/oneOf poorly, so this narrows to
// `"type": "string"` only — the common case of addressing a track by its exact name. TRADEOFF,
// documented rather than silently picked: TimelineOps::resolveTrack()'s `{"index": N}`
// disambiguation path for two tracks sharing a name is not expressible through this grammar — a
// duplicate-name op gets TimelineOps::validate's rejection message instead of succeeding, which
// the model can act on (e.g. rename) but not resolve via index. Still strictly better than `{}`,
// which was mangled on essentially every emission, string or object alike.
juce::var timelineOpsArraySchema() {
    const juce::String opsSchemaJson = R"json({
        "type": "array",
        "items": {
            "type": "object",
            "properties": {
                "op": {"type": "string", "enum": ["addTrack", "addInstrumentTrack", "placeClips", "writeLane",
                                                        "placeMidiClip", "setTempo", "setSongKey", "addMarker",
                                                        "makeSection", "placeSection", "clearRange"]},
                "bpm": {"type": "number"},
                "root": {"type": "string"},
                "scale": {"type": "string"},
                "beat": {"type": "number"},
                "kind": {"type": "string", "enum": ["midi", "automation"]},
                "name": {"type": "string"},
                "track": {"type": "string"},
                "tracks": {"type": "array", "items": {"type": "string"}},
                "clips": {"type": "array", "items": {"type": "object", "properties": {
                    "startBeat": {"type": "number"}, "lengthBeats": {"type": "number"},
                    "name": {"type": "string"},
                    "notes": {"type": "array", "items": {"type": "object", "properties": {
                        "startBeat": {"type": "number"}, "lengthBeats": {"type": "number"},
                        "pitch": {"type": "integer"}, "velocity": {"type": "integer"},
                        "channel": {"type": "integer"}, "chance": {"type": "integer"},
                        "repeat": {"type": "integer"}, "flam": {"type": "boolean"},
                        "nudge": {"type": "number"}, "condition": {"type": "string"}},
                        "required": ["startBeat", "lengthBeats", "pitch"]}}},
                    "required": ["startBeat", "lengthBeats", "notes"]}},
                "nodeUuid": {"type": "string"},
                "paramId": {"type": "string"},
                "points": {"type": "array", "items": {"type": "object", "properties": {
                    "beat": {"type": "number"}, "value": {"type": "number"},
                    "tension": {"type": "number"}, "curve": {"type": "integer"}},
                    "required": ["beat", "value"]}},
                "startBeat": {"type": "number"},
                "endBeat": {"type": "number"},
                "midBase64": {"type": "string"},
                "instrument": {"type": "string"},
                "poly": {"type": "boolean"},
                "instrumentId": {"type": "integer"},
                "inserts": {"type": "array", "items": {"type": "object", "properties": {
                    "type": {"type": "string"}, "id": {"type": "integer"},
                    "params": {"type": "object", "additionalProperties": true}},
                    "required": ["type"]}},
                "instrumentParams": {"type": "object", "additionalProperties": true},
                "envelope": {"type": "object", "properties": {
                    "id": {"type": "integer"},
                    "params": {"type": "object", "additionalProperties": true}}}
            },
            "required": ["op"]
        }
    })json";
    juce::var schema = juce::JSON::parse(opsSchemaJson);
    // "nodeId" (a node the same response creates) is resolved by AIIntegrationService's edit plan,
    // which rewrites it to "nodeUuid" before TimelineOps sees the op; TimelineOps::validate on its
    // own refuses the field as unknown.
    juce::DynamicObject::Ptr nodeId = new juce::DynamicObject();
    nodeId->setProperty("type", "integer");
    schema.getProperty("items", {})
        .getProperty("properties", {})
        .getDynamicObject()
        ->setProperty("nodeId", juce::var(nodeId.get()));
    return schema;
}

// The patch's modulation item, widened for the edit plan's "destParam": a modulation may name its
// target by parameter id instead of port, so "destPort" leaves "required" (validatePatch requires
// one of the two, and that both agree when both are given). getPatchSchema() itself keeps the
// shipped shape.
void allowDestParamOnModulations(juce::DynamicObject& properties) {
    auto* items = properties.getProperty("modulations").getProperty("items", {}).getDynamicObject();
    jassert(items != nullptr);
    if (items == nullptr)
        return;
    juce::DynamicObject::Ptr destParam = new juce::DynamicObject();
    destParam->setProperty("type", "string");
    items->getProperty("properties").getDynamicObject()->setProperty("destParam", juce::var(destParam.get()));
    items->setProperty("required", juce::Array<juce::var>({"source", "dest"}));
}
} // namespace

juce::var AIStateMapper::getPatchSchemaWithTimelineOps() {
    juce::var schema = getPatchSchema();
    auto* schemaObj = schema.getDynamicObject();
    jassert(schemaObj != nullptr);
    auto* properties = schemaObj->getProperty("properties").getDynamicObject();
    jassert(properties != nullptr);

    properties->setProperty("timelineOps", timelineOpsArraySchema());
    allowDestParamOnModulations(*properties);
    // Deliberately NOT added to "required": a patch-only response stays exactly as valid as it
    // was under getPatchSchema(), and the prompt tells the model when the key is warranted.
    return schema;
}

namespace {

juce::var schemaObject(const char* type) {
    auto* object = new juce::DynamicObject();
    object->setProperty("type", type);
    return juce::var(object);
}

juce::var textSchema() {
    juce::var text = schemaObject("string");
    text.getDynamicObject()->setProperty("minLength", 1);
    text.getDynamicObject()->setProperty("maxLength", 40);
    return text;
}

juce::var closedObjectSchema(juce::NamedValueSet properties, juce::StringArray required) {
    juce::var object = schemaObject("object");
    auto* dynamic = object.getDynamicObject();
    auto* props = new juce::DynamicObject();
    for (const auto& entry : properties)
        props->setProperty(entry.name, entry.value);
    dynamic->setProperty("properties", juce::var(props));
    juce::Array<juce::var> names;
    for (const auto& name : required)
        names.add(name);
    dynamic->setProperty("required", names);
    dynamic->setProperty("additionalProperties", false);
    return object;
}

juce::var arraySchema(const juce::var& items, int minItems, int maxItems) {
    juce::var array = schemaObject("array");
    array.getDynamicObject()->setProperty("items", items);
    array.getDynamicObject()->setProperty("minItems", minItems);
    if (maxItems > 0)
        array.getDynamicObject()->setProperty("maxItems", maxItems);
    return array;
}

// The edit plan's "module" key (Source/AI/ModuleRequest.h): the same closed shape the hosted server's schema has.
juce::var moduleRequestSchema() {
    juce::NamedValueSet item;
    item.set("node", schemaObject("integer"));
    item.set("param", schemaObject("string"));
    juce::var widget = schemaObject("string");
    juce::Array<juce::var> widgets;
    for (const char* name : {"auto", "knob", "knobLarge", "faderV", "faderH", "toggle", "choice"})
        widgets.add(name);
    widget.getDynamicObject()->setProperty("enum", widgets);
    item.set("widget", widget);
    item.set("label", textSchema());

    juce::NamedValueSet row;
    row.set("title", textSchema());
    row.set("items", arraySchema(closedObjectSchema(item, {"node", "param"}), 1, 0));

    juce::NamedValueSet face;
    juce::var width = schemaObject("number");
    juce::Array<juce::var> widths;
    for (const double step : {1.0, 1.5, 2.0, 2.5})
        widths.add(step);
    width.getDynamicObject()->setProperty("enum", widths);
    face.set("width", width);
    face.set("rows", arraySchema(closedObjectSchema(row, {"items"}), 1, 16));

    juce::NamedValueSet module;
    module.set("name", textSchema());
    module.set("members", arraySchema(schemaObject("integer"), 2, 32));
    module.set("face", closedObjectSchema(face, {"rows"}));
    return closedObjectSchema(module, {"name", "members", "face"});
}

// The edit plan's "quickControls" key (Source/AI/QuickControls.h), closed as the reader wants it.
juce::var quickControlsSchema() {
    juce::NamedValueSet control;
    control.set("node", schemaObject("integer"));
    control.set("param", schemaObject("string"));
    control.set("label", textSchema());
    control.set("asked", schemaObject("boolean"));

    juce::var note = textSchema();
    note.getDynamicObject()->setProperty("maxLength", QuickControlsRequest::kMaxNote);
    juce::var sound = textSchema();
    sound.getDynamicObject()->setProperty("maxLength", ProjectSound::kMaxName);

    juce::NamedValueSet request;
    request.set("sound", sound);
    request.set("members", arraySchema(schemaObject("integer"), 1, ProjectSound::kMaxNodes));
    request.set("controls",
                arraySchema(closedObjectSchema(control, {"node", "param"}), 1, QuickControlsRequest::kMaxControls));
    request.set("count", schemaObject("integer"));
    request.set("note", note);
    return closedObjectSchema(request, {"sound", "members", "controls"});
}

// The edit plan's "macroHeader" key (Source/AI/MacroHeaderEdit.h): every field but the module's name is optional.
juce::var macroHeaderSchema() {
    const auto words = [](const juce::StringArray& allowed) {
        juce::var schema = schemaObject("string");
        juce::Array<juce::var> list;
        for (const auto& word : allowed)
            list.add(word);
        schema.getDynamicObject()->setProperty("enum", list);
        return schema;
    };
    juce::var sound = textSchema();
    sound.getDynamicObject()->setProperty("maxLength", ProjectSound::kMaxName);
    juce::NamedValueSet request;
    request.set("sound", sound);
    request.set("icon", words(MacroFaceHeader::iconWords()));
    request.set("title", words(MacroFaceHeader::titleWords()));
    request.set("between", words(MacroFaceHeader::betweenWords()));
    return closedObjectSchema(request, {"sound"});
}

} // namespace

juce::var AIStateMapper::getProjectEditSchema(bool quickControls, bool macroHeader) {
    juce::var schema = getPatchSchemaWithTimelineOps();
    auto* properties = schema.getDynamicObject()->getProperty("properties").getDynamicObject();
    jassert(properties != nullptr);
    const juce::var song = juce::JSON::parse(juce::String(synth::generated::kSongPlanSchemaJson));
    jassert(!song.isVoid());
    properties->setProperty("song", song);                    // not required: a plan without a song layout stays valid
    properties->setProperty("module", moduleRequestSchema()); // not required either: only a request for one module
    if (quickControls) // offered only when asked for, so a small model never writes it into another answer
        properties->setProperty(QuickControlsRequest::kKey, quickControlsSchema());
    if (macroHeader)
        properties->setProperty(MacroHeaderRequest::kKey, macroHeaderSchema());
    // The decoder writes keys in this order, so the modulations that name a new track's insert and envelope ids come
    // after the timelineOps that create them: a small model cannot write the ids first and invent a target.
    for (const char* name : {"modulations", "removeModulations", "module"})
        if (properties->hasProperty(name)) {
            const juce::var value = properties->getProperty(name);
            properties->removeProperty(name);
            properties->setProperty(name, value);
        }
    boundRunawayValues(schema);
    return schema;
}

// Offered both, a small local model wrote most whole tracks as placeClips with one JSON object per note: each note
// costs about three times the tokens of a "start:length:pitch:velocity" pattern entry, the clips came out one or two
// bars long instead of a song, and most of them failed validation. With the clip ops out of the grammar every answer is
// a song layout, which SongLayout expands into clips (measured in docs/ai/ollama-provider.md, "Songs").
juce::var AIStateMapper::getLocalSongSchema() {
    juce::var schema = getProjectEditSchema();
    auto* properties = schema.getDynamicObject()->getProperty("properties").getDynamicObject();
    auto* opProperties = properties->getProperty("timelineOps")
                             .getProperty("items", {})
                             .getProperty("properties", {})
                             .getDynamicObject();
    jassert(opProperties != nullptr);
    juce::Array<juce::var> ops;
    for (const auto& op : *opProperties->getProperty("op").getProperty("enum", {}).getArray())
        if (op != "placeClips" && op != "placeMidiClip" && op != "makeSection" && op != "placeSection" &&
            op != "clearRange")
            ops.add(op);
    opProperties->getProperty("op").getDynamicObject()->setProperty("enum", ops);
    opProperties->removeProperty("clips");
    properties->removeProperty("module"); // a whole song is never one module
    juce::Array<juce::var> required = *schema.getProperty("required", {}).getArray();
    required.addIfNotAlreadyThere("timelineOps");
    required.addIfNotAlreadyThere("song");
    schema.getDynamicObject()->setProperty("required", required);
    return schema;
}

juce::var AIStateMapper::withClosedParamKeys(const juce::var& schema) {
    // A copy: the schema a caller holds is shared with the hosted path, which keeps its keys open.
    juce::var closed = juce::JSON::parse(juce::JSON::toString(schema, true));
    auto* nodeItems =
        closed.getProperty("properties", {}).getProperty("nodes", {}).getProperty("items", {}).getDynamicObject();
    if (nodeItems == nullptr)
        return closed;

    // One branch per module: the type is that module and `params` holds only its own ids. A single shared key set
    // would allow another module's id, and at 350 ids it does not even compile in Ollama's ggml runner.
    juce::Array<juce::var> branches;
    for (const auto& type : authorableModuleTypes()) {
        auto processor = createModule(type);
        if (!processor)
            continue;
        juce::var branch = juce::JSON::parse(juce::JSON::toString(juce::var(nodeItems), true));
        auto* properties = branch.getProperty("properties", {}).getDynamicObject();
        jassert(properties != nullptr);
        juce::DynamicObject::Ptr typeDef = new juce::DynamicObject();
        typeDef->setProperty("type", "string");
        typeDef->setProperty("enum", juce::var(juce::Array<juce::var>({type})));
        properties->setProperty("type", juce::var(typeDef.get()));
        properties->setProperty("params", closedParamsFor(*processor));
        branches.add(branch);
    }
    juce::DynamicObject::Ptr anyOf = new juce::DynamicObject();
    anyOf->setProperty("anyOf", juce::var(branches));
    closed.getProperty("properties", {})
        .getProperty("nodes", {})
        .getDynamicObject()
        ->setProperty("items", juce::var(anyOf.get()));
    return closed;
}

} // namespace synth
