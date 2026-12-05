/*
    AIEvalHarness — offline quality evaluation of AI-generated patches against golden prompts.

    AIPatchHarness (Tools/AIPatchHarness) answers "did the model's answer pass validatePatch and
    survive the retry path" — a syntactic question. This tool answers a different one: of the
    patches that DID make it into the graph, are they actually usable synthesizer patches? A
    patch can be perfectly schema-valid and still be silent (nothing wired to Audio Output) or
    dangling (an oscillator nobody connected to anything).

    It replays a fixed set of 30-50 realistic prompts through the exact production path an
    Apply/Merge click takes, then runs synth::evaluatePatch() (Source/AI/PatchEval.h) against the
    resulting graph for every prompt that actually applied:

        AIIntegrationService::sendMessage(useStructuredOutput=true)
          -> applyPatchWithRetry(...)             # what the user actually ends up with
          -> evaluatePatch(graph)                 # has an output? connects? params in range?

    This is what lets a cheaper/local candidate model be compared against the current default
    without guessing — see Tools/AIEvalHarness/README.md for how to use the numbers to decide.
    Because it needs a live model it is excluded from the test target and from CI; build it
    explicitly with -DENABLE_AI_HARNESS=ON.

        ./build/Tools/AIEvalHarness/AIEvalHarness [--provider ollama|remote] [--model M]
                                                   [--runs N] [--host URL] [--json OUT]
                                                   [--mode patch|timeline|project|track]
                                                   [--timeout-ms N] [--save-projects DIR]
                                                   [--replay RESULTS.json] [--check-project BUNDLE]
                                                   [--dump-module-catalog FILE] [--dump-local-prompt REQUEST]
                                                   [--render-peaks BUNDLE_OR_DIR] [--keep-audio DIR]
                                                   [--gain-stage] [--save-staged DIR]
                                                   [--project-prompt-version N] [--local-prompt minimal|full]
                                                   [--think true|false] [--temperature X] [--seed N]

    --provider ollama (default) talks to Ollama's own /api/chat directly, same as before.
    --provider remote talks to a local synth-platform inference service instead
    (RemoteProvider, Source/AI/RemoteProvider.h) — the service picks its own model server-side
    per its own INFERENCE_PROVIDER/INFERENCE_MODEL_ID config, so --model is a label for the
    report only in this mode, not something sent over the wire. This is what lets a model be
    scored through the exact stack a user hits (client -> service -> Ollama/Groq) instead of an
    approximation of it.

    --mode timeline replays a separate scenario set that exercises
    getPatchSchemaWithTimelineOps() instead of getPatchSchema() — the same request path
    (OllamaProvider::processRequest -> `format` field), just the extended schema. This exists to
    verify structured-output corruption fixes (P6-13) against BOTH schemas the client actually
    sends locally, not just the plain patch one — they are not separate decoding surfaces.

    --mode project asks the edit-plan path (sendProjectMessage) for eight sound-design and pattern requests
    ("a plucky lead track", "a bass track with a filter envelope", "add a filter envelope" to an
    existing patch, "an acid bassline track", a four-on-the-floor kick, ...) and scores two things per
    answer: does the plan preview as valid, and does it have the right SHAPE (an envelope that plucks,
    an envelope on a filter's cutoff, a kick on every beat). See ProjectMode.h and
    Source/AI/SoundShapeChecks.h.

    --mode track sends ten whole-track requests ("an upbeat dark techno track with sparkling
    sounds", ...) through the same path and checks only that a track came back (3+ tracks, notes on
    at least two). Listen to the --json responses for the rest.

    --save-projects DIR (mode project/track) applies every plan that previews valid for real and saves it as
    DIR/<model>-<scenario>-run<N>.agsproj, to open in the app and listen to. --replay RESULTS.json
    (with --save-projects) makes no model calls: it does the same for each record of an earlier --json
    file. --check-project BUNDLE prints what a saved bundle holds. --timeout-ms N sets the provider's
    request timeout; the harness's own waits become N + 30 s. --render-peaks BUNDLE_OR_DIR (with
    optional --json FILE) renders each bundle offline and prints its master peak and per-track peak and RMS in dBFS;
    --keep-audio DIR also saves each master as DIR/<bundle name>.wav (16-bit) to listen to.
    --gain-stage (with --render-peaks) first runs the app's gain pass on every channel, prints each fader move and
    reports the staged peaks; --save-staged DIR saves the staged project as DIR/<bundle name>.
    See Tools/AIEvalHarness/README.md.

    --think/--temperature/--seed are --provider ollama only (ignored, with a warning, for
    --provider remote) and are for REPRODUCIBILITY of a corruption investigation, not production
    defaults: all three are unset by default, which sends exactly the request body this harness
    always has. Pass --think false to test disabling Ollama's reasoning-model `think` field as a
    candidate fix for reasoning text leaking into constrained JSON output.

    Exit code is 0 whenever the run completed, whatever the pass rate — the scorecard is the
    output, not a pass/fail verdict.
*/

#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/AIProvider.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/OllamaProvider.h"
#include "AI/PatchEval.h"
#include "AI/RemoteProvider.h"
#include "ProjectMode.h"
#include "RenderPeaks.h"
#include "SaveProjects.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <cstdio>
#include <optional>
#include <vector>

namespace {

// One replayed scenario: what the user types, and what patch (if any) is already on the
// canvas when they type it. `seedPatch` is applied trusted, exactly as loading a preset
// would, so merge-mode prompts see realistic pre-existing node ids.
struct Scenario {
    const char* name;
    const char* prompt;
    bool mergeMode;
    const char* seedPatch; // nullptr for a from-scratch (replace-mode) request
};

// A small but real starting patch: MIDI -> Oscillator -> Filter -> VCA -> Output.
constexpr const char* kBasicPatch = R"({
  "nodes": [
    {"id": 1, "type": "Poly MIDI"},
    {"id": 2, "type": "Oscillator", "params": {"waveform": "Saw"}},
    {"id": 3, "type": "Filter", "params": {"cutoff": 2000.0}},
    {"id": 4, "type": "VCA"},
    {"id": 5, "type": "Audio Output"}
  ],
  "connections": [
    {"src": 1, "srcPort": -1, "dst": 2, "dstPort": -1},
    {"src": 2, "srcPort": 0, "dst": 3, "dstPort": 0},
    {"src": 3, "srcPort": 0, "dst": 4, "dstPort": 0},
    {"src": 4, "srcPort": 0, "dst": 5, "dstPort": 0}
  ]
})";

// 40 prompts a real user would plausibly type, spanning both modes and every module family
// (oscillators, filters, envelopes, every FX module, poly/sequencing, external MIDI, and
// parameter-only tweaks). Kept as one flat golden set rather than per-prompt bespoke
// assertions: every scenario is scored on the same three structural checks in PatchEval.h, so
// what varies across scenarios is coverage of the module surface, not the pass criteria.
const std::vector<Scenario>& scenarios() {
    static const std::vector<Scenario> s = {
        // --- from scratch (replace mode) ---
        {"basic-bass", "Create a fat analog bass patch", false, nullptr},
        {"pluck", "Make a short plucky lead sound", false, nullptr},
        {"pad", "Build a warm evolving pad with a slow filter sweep", false, nullptr},
        {"acid", "Create an acid bassline with a resonant filter and a sequencer", false, nullptr},
        {"bell", "Design a bell-like FM tone", false, nullptr},
        {"drone", "Make a dark drone with reverb", false, nullptr},
        {"stab", "Create a bright synth stab with a fast envelope", false, nullptr},
        {"organ", "Build a simple organ patch with multiple oscillators", false, nullptr},
        {"noise-sweep", "Make a white noise sweep riser", false, nullptr},
        {"poly-keys", "Create a polyphonic keys patch with chorus", false, nullptr},
        {"mastering-chain", "Build a patch with compression and limiting on the output", false, nullptr},
        {"flanger-sweep", "Create a swirling flanger effect on a saw wave", false, nullptr},
        {"poly-pad", "Build a polyphonic pad using Poly MIDI and a voice mixer", false, nullptr},
        {"sequenced-arp", "Make a sequenced arpeggio with a poly sequencer", false, nullptr},
        {"sidechain-pump", "Create a pumping bass sound with heavy compression", false, nullptr},
        {"ext-midi-lead", "Build a lead patch driven by external MIDI input", false, nullptr},
        {"double-osc-unison", "Create a thick unison lead with two oscillators", false, nullptr},
        {"ambient-wash", "Design an ambient wash with chorus, phaser, and reverb", false, nullptr},
        {"percussive-pluck", "Make a percussive pluck with a fast filter envelope", false, nullptr},
        {"vintage-organ", "Build a vintage organ patch with a slow chorus and a flanger", false, nullptr},

        // --- modify an existing patch (merge mode) ---
        {"add-reverb", "Add reverb to the end of the chain", true, kBasicPatch},
        {"add-lfo-cutoff", "Add an LFO modulating the filter cutoff", true, kBasicPatch},
        {"brighter", "Make it brighter", true, kBasicPatch},
        {"add-delay", "Add a delay after the filter", true, kBasicPatch},
        {"change-wave", "Change the oscillator to a square wave", true, kBasicPatch},
        {"add-env", "Add an amp envelope controlling the VCA", true, kBasicPatch},
        {"remove-filter", "Remove the filter from the patch", true, kBasicPatch},
        {"add-distortion", "Add some distortion for grit", true, kBasicPatch},
        {"detune", "Detune the oscillator slightly for width", true, kBasicPatch},
        {"add-chorus-delay", "Add chorus and then a delay at the end", true, kBasicPatch},
        {"slower-attack", "Make the attack slower", true, kBasicPatch},
        {"more-resonance", "Increase the filter resonance", true, kBasicPatch},
        {"add-compressor", "Add a compressor for punch", true, kBasicPatch},
        {"add-limiter", "Add a limiter at the very end", true, kBasicPatch},
        {"add-flanger", "Add a flanger for movement", true, kBasicPatch},
        {"add-lfo-pitch", "Add an LFO for subtle pitch vibrato", true, kBasicPatch},
        {"add-filter-env", "Add a filter envelope controlling the cutoff", true, kBasicPatch},
        {"quieter", "Make it quieter", true, kBasicPatch},
        {"remove-vca", "Remove the VCA", true, kBasicPatch},
        {"attenuverted-lfo", "Add an LFO modulating the cutoff at reduced depth", true, kBasicPatch},
    };
    return s;
}

// A separate, small scenario set exercising getPatchSchemaWithTimelineOps() (AIStateMapperSchema.cpp)
// instead of getPatchSchema() — same request path, extended schema (P6-13). All merge-mode
// against kBasicPatch so "## Automation targets" has a real uuid to write a lane against.
const std::vector<Scenario>& timelineScenarios() {
    static const std::vector<Scenario> s = {
        {"add-lead-track", "Add a MIDI track called Lead and put a simple four-note melody on it", true, kBasicPatch},
        {"add-bass-track", "Create a track called Bass with a short repeating bassline", true, kBasicPatch},
        {"sweep-cutoff", "Automate the filter cutoff to sweep up over 8 beats", true, kBasicPatch},
        {"fade-in", "Automate the VCA level to fade in over the first 4 bars", true, kBasicPatch},
        {"two-tracks", "Create two tracks, Lead and Pad, each with a short pattern", true, kBasicPatch},
        {"drum-pattern", "Add a track called Drums and place a simple four-on-the-floor pattern on it", true,
         kBasicPatch},
        {"resonance-sweep", "Sweep the filter resonance down over the first 4 bars", true, kBasicPatch},
        {"brighten-and-automate", "Make it brighter and automate a slow filter opening across 16 beats", true,
         kBasicPatch},
    };
    return s;
}

juce::String argValue(const juce::StringArray& args, const juce::String& flag, const juce::String& fallback) {
    int i = args.indexOf(flag);
    if (i >= 0 && i + 1 < args.size())
        return args[i + 1];
    return fallback;
}

enum class ProviderKind { ollama, remote };

// P6-13 reproducibility knobs — see the file header comment. Every field unset (the default)
// means "send exactly what this harness always sent."
struct SamplingArgs {
    std::optional<bool> think;
    std::optional<double> temperature;
    std::optional<int> seed;
};

// Builds the exact AIProvider a live Apply/Merge click would use, so this harness measures the
// stack a user actually hits rather than an approximation of it. Both branches setTestMode(true)
// on the concrete type (not virtual on AIProvider) before it's upcast, so the callback below
// fires synchronously with no message loop running here.
std::unique_ptr<synth::AIProvider> makeProvider(ProviderKind kind, const juce::String& host, const juce::String& model,
                                                const SamplingArgs& sampling, int requestTimeoutMs = 0) {
    if (kind == ProviderKind::remote) {
        auto provider = std::make_unique<synth::RemoteProvider>(host);
        provider->setTestMode(true);
        provider->setModel(model);
        if (requestTimeoutMs > 0)
            provider->setRequestTimeoutMs(requestTimeoutMs);
        return provider;
    }

    auto provider = std::make_unique<synth::OllamaProvider>(host);
    provider->setTestMode(true);
    provider->setModel(model);
    provider->setSamplingOptions({sampling.think, sampling.temperature, sampling.seed});
    if (requestTimeoutMs > 0)
        provider->setRequestTimeoutMs(requestTimeoutMs);
    return provider;
}

// Result of replaying one scenario once.
struct Outcome {
    bool responded = false;         // the provider returned a successful completion at all
    bool appliedAfterRetry = false; // what the user actually ends up with
    juce::String applyError;

    // Only meaningful when appliedAfterRetry is true — there is no graph worth scoring otherwise.
    bool evaluated = false;
    synth::PatchEvalResult eval;

    // Only populated when timelineMode is true. A malformed/corrupted "timelineOps" is the P6-13
    // signal this harness's --mode timeline exists to surface, mirroring how a corrupted
    // "waveform" choice value already surfaces as applyError above.
    bool timelineOpsPresent = false;
    bool timelineOpsOk = false;
    juce::String timelineOpsError;

    juce::String response; // the model's raw answer, so a failure can be read back from --json
};

Outcome runScenario(const Scenario& scenario, ProviderKind providerKind, const juce::String& host,
                    const juce::String& model, const SamplingArgs& sampling, bool timelineMode, int requestTimeoutMs,
                    int outerWaitMs) {
    Outcome outcome;

    juce::AudioProcessorGraph graph;
    synth::prepareGraphForPatchEval(graph);

    if (scenario.seedPatch != nullptr) {
        juce::var seed = juce::JSON::parse(juce::String(scenario.seedPatch));
        // trusted=true: this is our own fixture, not model output.
        if (!synth::AIStateMapper::applyJSONToGraph(seed, graph, /*clearExisting=*/true, /*trusted=*/true)) {
            outcome.applyError = "harness error: seed patch failed to apply";
            return outcome;
        }
    }

    synth::AIIntegrationService service(graph);
    service.setProvider(makeProvider(providerKind, host, model, sampling, requestTimeoutMs));
    // setProvider() re-pushes the service's own 240 s default, overwriting the timeout makeProvider() set.
    if (requestTimeoutMs > 0)
        service.setRequestTimeoutMs(requestTimeoutMs);

    synth::TimelineDoc timelineDoc;
    synth::TransportService transport;
    if (timelineMode) {
        service.setTimelineContext(&timelineDoc, &transport);
        service.setTimelineToolsEnabled(true);
    }

    juce::WaitableEvent done;
    juce::String responseText;
    bool success = false;

    service.sendMessage(
        scenario.prompt,
        [&](const synth::AIProvider::AIResponse& response) {
            responseText = response.success ? response.content : response.error.message;
            success = response.success;
            done.signal();
        },
        /*useStructuredOutput=*/true);

    // Must exceed the provider's request timeout (240 s by default, --timeout-ms otherwise) with margin, or
    // this outer wait fires first and reports a vague "timed out" instead of the provider's own message.
    if (!done.wait(outerWaitMs)) {
        outcome.applyError = "timed out waiting for model";
        return outcome;
    }
    if (!success) {
        outcome.applyError = "provider error: " + responseText;
        return outcome;
    }
    outcome.responded = true;
    outcome.response = responseText;

    if (timelineMode) {
        const juce::var envelope = synth::AIIntegrationService::extractTimelineOps(responseText);
        if (!envelope.isVoid()) {
            outcome.timelineOpsPresent = true;
            const auto tlResult = service.previewTimelineOps(envelope);
            outcome.timelineOpsOk = tlResult.ok;
            outcome.timelineOpsError = tlResult.message;
        }
    }

    juce::WaitableEvent applied;
    service.applyPatchWithRetry(responseText, scenario.mergeMode, [&](bool ok, const juce::String& error) {
        outcome.appliedAfterRetry = ok;
        outcome.applyError = error;
        applied.signal();
    });

    if (!applied.wait(juce::jmax(600000, outerWaitMs * 2))) {
        outcome.applyError = "timed out during retry";
        return outcome;
    }

    if (outcome.appliedAfterRetry) {
        outcome.eval = synth::evaluatePatch(graph);
        outcome.evaluated = true;
    }

    return outcome;
}

// --think/--temperature/--seed into `sampling`; false (after saying why) on a bad --think.
bool parseSampling(const juce::StringArray& args, SamplingArgs& sampling) {
    const juce::String thinkFlag = argValue(args, "--think", "");
    if (thinkFlag.isNotEmpty()) {
        if (thinkFlag != "true" && thinkFlag != "false") {
            std::fprintf(stderr, "unknown --think \"%s\" (expected \"true\" or \"false\")\n", thinkFlag.toRawUTF8());
            return false;
        }
        sampling.think = (thinkFlag == "true");
    }
    const juce::String temperatureFlag = argValue(args, "--temperature", "");
    if (temperatureFlag.isNotEmpty())
        sampling.temperature = temperatureFlag.getDoubleValue();
    const juce::String seedFlag = argValue(args, "--seed", "");
    if (seedFlag.isNotEmpty())
        sampling.seed = seedFlag.getIntValue();
    return true;
}

// --timeout-ms into `requestTimeoutMs` (0 = unset); false (after saying why) on a non-positive value. It is the
// provider's request timeout; the harness's own waits are N + 30 s so the provider's message, not a vague outer
// "timed out", is what gets reported. Unset keeps the 240 s defaults.
bool parseTimeoutMs(const juce::StringArray& args, int& requestTimeoutMs) {
    const juce::String flag = argValue(args, "--timeout-ms", "");
    requestTimeoutMs = flag.getIntValue();
    if (flag.isNotEmpty() && requestTimeoutMs <= 0) {
        std::fprintf(stderr, "--timeout-ms needs a positive number of milliseconds (got \"%s\")\n", flag.toRawUTF8());
        return false;
    }
    return true;
}

// Everything `--mode project` / `--mode track` needs from the command line.
struct ProjectRun {
    ProviderKind providerKind;
    juce::String providerFlag, host, model;
    int runs;
    juce::String modeFlag, jsonOut;
    SamplingArgs sampling;
    int requestTimeoutMs, outerWaitMs;
    juce::File saveDir;            // empty = do not save
    const juce::StringArray& args; // read for --project-prompt-version (0 = the app's own pin) and --local-prompt
};

int runProjectOrTrack(const ProjectRun& r) {
    const auto& list = r.modeFlag == "track" ? project_mode::fullTrackScenarios() : project_mode::scenarios();
    std::printf("AIEvalHarness  provider=%s  host=%s  model=%s  runs=%d  mode=%s  scenarios=%d\n",
                r.providerFlag.toRawUTF8(), r.host.toRawUTF8(), r.model.toRawUTF8(), r.runs, r.modeFlag.toRawUTF8(),
                (int)list.size());
    juce::DynamicObject::Ptr header = new juce::DynamicObject();
    header->setProperty("provider", r.providerFlag);
    header->setProperty("model", r.model);
    header->setProperty("runs", r.runs);
    header->setProperty("mode", r.modeFlag);
    std::optional<save_projects::Environment> saveEnv;
    project_mode::RunOptions options;
    options.outerWaitMs = r.outerWaitMs;
    options.requestTimeoutMs = r.requestTimeoutMs;
    options.projectPromptVersion = argValue(r.args, "--project-prompt-version", "0").getIntValue();
    options.localPrompt = argValue(r.args, "--local-prompt", "minimal");
    if (r.saveDir != juce::File()) {
        saveEnv.emplace();
        options.saveHook = save_projects::makeSaveHook(*saveEnv, r.saveDir, r.model);
    }
    return project_mode::runAll(
        list, r.modeFlag.toRawUTF8(), r.runs,
        [&] { return makeProvider(r.providerKind, r.host, r.model, r.sampling, r.requestTimeoutMs); }, r.jsonOut,
        header, options);
}

// `--check-project` and `--render-peaks`: return -1 when neither flag is present.
int runBundleFlagIfAsked(const juce::StringArray& args) {
    const juce::String checkFlag = argValue(args, "--check-project", "");
    if (checkFlag.isNotEmpty())
        return save_projects::checkProject(juce::File::getCurrentWorkingDirectory().getChildFile(checkFlag));
    const juce::String flag = argValue(args, "--render-peaks", "");
    if (flag.isEmpty())
        return -1;
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const juce::String json = argValue(args, "--json", "");
    save_projects::Environment env;
    const juce::String keepAudio = argValue(args, "--keep-audio", "");
    render_peaks::StagingOptions staging;
    staging.gainStage = args.contains("--gain-stage");
    const juce::String savedStaged = argValue(args, "--save-staged", "");
    if (savedStaged.isNotEmpty())
        staging.saveStagedDir = cwd.getChildFile(savedStaged);
    return render_peaks::run(env, cwd.getChildFile(flag), json.isEmpty() ? juce::File() : cwd.getChildFile(json),
                             keepAudio.isEmpty() ? juce::File() : cwd.getChildFile(keepAudio), staging);
}

// `--dump-module-catalog FILE` (no provider or model needed): write the catalog and exit; -1 if absent.
int runDumpModuleCatalogIfAsked(const juce::StringArray& args) {
    const juce::String flag = argValue(args, "--dump-module-catalog", "");
    if (flag.isEmpty())
        return -1;
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(flag);
    if (!file.replaceWithText(synth::AIStateMapper::getModuleCatalogJson(), false, false, "\n")) {
        std::fprintf(stderr, "could not write %s\n", file.getFullPathName().toRawUTF8());
        return 1;
    }
    std::printf("wrote %s\n", file.getFullPathName().toRawUTF8());
    return 0;
}

// `--dump-local-prompt "<request>"` (no provider or model needed): print the local system prompt and its size for that
// request, as the minimal prompt builds it (the project is empty), and exit; -1 if absent.
int runDumpLocalPromptIfAsked(const juce::StringArray& args) {
    const juce::String request = argValue(args, "--dump-local-prompt", "");
    if (request.isEmpty())
        return -1;
    juce::AudioProcessorGraph graph;
    synth::prepareGraphForPatchEval(graph);
    synth::AIIntegrationService service(graph);
    const auto prompt = service.buildLocalProjectSystemPrompt(request);
    std::printf("%s\n\n[%d bytes]\n", prompt.toRawUTF8(), (int)prompt.getNumBytesAsUTF8());
    return 0;
}

// --only a,b,c replays just those scenarios (by name) and --limit N the first N, so a slow
// local model can be measured on a subset that finishes in one sitting.
std::vector<Scenario> selectScenarios(const std::vector<Scenario>& all, const juce::StringArray& args) {
    juce::StringArray onlyNames;
    onlyNames.addTokens(argValue(args, "--only", ""), ",", "");
    onlyNames.trim();
    onlyNames.removeEmptyStrings();
    const int limit = argValue(args, "--limit", "0").getIntValue();
    std::vector<Scenario> picked;
    for (const auto& scenario : all) {
        if (!onlyNames.isEmpty() && !onlyNames.contains(scenario.name))
            continue;
        if (limit > 0 && (int)picked.size() >= limit)
            break;
        picked.push_back(scenario);
    }
    if (picked.empty())
        std::fprintf(stderr, "--only/--limit matched no scenario\n");
    return picked;
}

int runDumpFlagIfAsked(const juce::StringArray& args) {
    const int catalogExit = runDumpModuleCatalogIfAsked(args);
    return catalogExit >= 0 ? catalogExit : runDumpLocalPromptIfAsked(args);
}

} // namespace

int main(int argc, char* argv[]) {
    juce::ScopedJuceInitialiser_GUI juceInit;

    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add(juce::String(argv[i]));

    if (const int dumpExit = runDumpFlagIfAsked(args); dumpExit >= 0)
        return dumpExit;
    // Reading or rendering a saved bundle needs neither a provider nor a model.
    if (const int bundleExit = runBundleFlagIfAsked(args); bundleExit >= 0)
        return bundleExit;

    const juce::String providerFlag = argValue(args, "--provider", "ollama");
    if (providerFlag != "ollama" && providerFlag != "remote") {
        std::fprintf(stderr, "unknown --provider \"%s\" (expected \"ollama\" or \"remote\")\n",
                     providerFlag.toRawUTF8());
        return 1;
    }
    const ProviderKind providerKind = providerFlag == "remote" ? ProviderKind::remote : ProviderKind::ollama;

    const juce::String defaultHost =
        providerKind == ProviderKind::remote ? "http://localhost:8787" : "http://localhost:11434";
    const juce::String host = argValue(args, "--host", defaultHost);
    const juce::String model = argValue(args, "--model", "gemma4:12b-it-qat");
    const int runs = juce::jmax(1, argValue(args, "--runs", "1").getIntValue());
    const juce::String jsonOut = argValue(args, "--json", "");

    int requestTimeoutMs = 0;
    if (!parseTimeoutMs(args, requestTimeoutMs))
        return 1;
    const int outerWaitMs = requestTimeoutMs > 0 ? requestTimeoutMs + 30000 : 270000;

    const juce::String saveDirFlag = argValue(args, "--save-projects", "");
    const juce::File saveDir =
        saveDirFlag.isEmpty() ? juce::File() : juce::File::getCurrentWorkingDirectory().getChildFile(saveDirFlag);
    const juce::String replayFlag = argValue(args, "--replay", "");
    if (replayFlag.isNotEmpty()) {
        if (saveDirFlag.isEmpty()) {
            std::fprintf(stderr, "--replay needs --save-projects <dir> to say where the projects go\n");
            return 1;
        }
        const save_projects::Environment env;
        return save_projects::replay(env, juce::File::getCurrentWorkingDirectory().getChildFile(replayFlag), saveDir);
    }
    const juce::String modeFlag = argValue(args, "--mode", "patch");
    if (modeFlag != "patch" && modeFlag != "timeline" && modeFlag != "project" && modeFlag != "track") {
        std::fprintf(stderr, "unknown --mode \"%s\" (expected \"patch\", \"timeline\", \"project\" or \"track\")\n",
                     modeFlag.toRawUTF8());
        return 1;
    }
    const bool timelineMode = modeFlag == "timeline";
    if (saveDirFlag.isNotEmpty() && modeFlag != "project" && modeFlag != "track") {
        std::fprintf(stderr, "--save-projects needs --mode project or --mode track\n");
        return 1;
    }

    SamplingArgs sampling;
    if (!parseSampling(args, sampling))
        return 1;
    if (providerKind == ProviderKind::remote && (sampling.think || sampling.temperature || sampling.seed))
        std::fprintf(stderr, "warning: --think/--temperature/--seed are --provider ollama only; ignored here\n");

    if (modeFlag == "project" || modeFlag == "track")
        return runProjectOrTrack({providerKind, providerFlag, host, model, runs, modeFlag, jsonOut, sampling,
                                  requestTimeoutMs, outerWaitMs, saveDir, args});

    const auto activeScenarios = selectScenarios(timelineMode ? timelineScenarios() : scenarios(), args);
    if (activeScenarios.empty())
        return 1;

    std::printf("AIEvalHarness  provider=%s  host=%s  model=%s  runs=%d  mode=%s  scenarios=%d\n",
                providerFlag.toRawUTF8(), host.toRawUTF8(), model.toRawUTF8(), runs, modeFlag.toRawUTF8(),
                (int)activeScenarios.size());
    std::printf("%-20s %-6s %s\n", "scenario", "run", "outcome");
    std::printf("--------------------------------------------------------------------\n");

    int total = 0, providerErrors = 0, notApplied = 0, applied = 0;
    int passOutput = 0, passConnects = 0, passParams = 0, passAll = 0;
    int timelineOpsSeen = 0, timelineOpsCorrupted = 0;
    juce::Array<juce::var> records;

    for (int run = 1; run <= runs; ++run) {
        for (const auto& scenario : activeScenarios) {
            const auto startMs = juce::Time::currentTimeMillis();
            const auto outcome =
                runScenario(scenario, providerKind, host, model, sampling, timelineMode, requestTimeoutMs, outerWaitMs);
            const auto endMs = juce::Time::currentTimeMillis();
            ++total;

            juce::String label;
            if (!outcome.responded) {
                ++providerErrors;
                label = "PROVIDER-ERROR " + outcome.applyError;
            } else if (!outcome.appliedAfterRetry) {
                ++notApplied;
                label = "NOT-APPLIED " + outcome.applyError;
            } else {
                ++applied;
                const auto& e = outcome.eval;
                if (e.hasAudioOutput)
                    ++passOutput;
                if (e.sourceReachesOutput)
                    ++passConnects;
                if (e.allParamsInRange)
                    ++passParams;
                if (e.passed())
                    ++passAll;
                label = e.passed() ? "PASS" : ("FAIL " + e.detail);
            }
            if (outcome.timelineOpsPresent) {
                ++timelineOpsSeen;
                if (!outcome.timelineOpsOk) {
                    ++timelineOpsCorrupted;
                    label += " | TIMELINEOPS-REJECTED " + outcome.timelineOpsError;
                }
            }

            std::printf("%-20s %-6d %s\n", scenario.name, run, label.toRawUTF8());
            std::fflush(stdout);

            juce::DynamicObject::Ptr rec = new juce::DynamicObject();
            rec->setProperty("scenario", scenario.name);
            rec->setProperty("run", run);
            rec->setProperty("prompt", scenario.prompt);
            rec->setProperty("startMs", startMs);
            rec->setProperty("endMs", endMs);
            rec->setProperty("merge", scenario.mergeMode);
            rec->setProperty("responded", outcome.responded);
            rec->setProperty("appliedAfterRetry", outcome.appliedAfterRetry);
            rec->setProperty("applyError", outcome.applyError);
            if (outcome.evaluated) {
                rec->setProperty("hasAudioOutput", outcome.eval.hasAudioOutput);
                rec->setProperty("sourceReachesOutput", outcome.eval.sourceReachesOutput);
                rec->setProperty("allParamsInRange", outcome.eval.allParamsInRange);
                rec->setProperty("detail", outcome.eval.detail);
            }
            if (outcome.timelineOpsPresent) {
                rec->setProperty("timelineOpsOk", outcome.timelineOpsOk);
                rec->setProperty("timelineOpsError", outcome.timelineOpsError);
            }
            rec->setProperty("response", outcome.response);
            records.add(juce::var(rec.get()));
        }
    }

    // Quality is only meaningful for patches that actually applied — a provider error or a
    // rejected patch can't be scored against PatchEval, so `applied` (not `total`) is the
    // denominator for every rate below.
    const double rate = applied > 0 ? (100.0 * passAll / applied) : 0.0;

    std::printf("\n=================== SUMMARY ===================\n");
    std::printf("attempts (model responded): %d / %d\n", total - providerErrors, total);
    std::printf("applied (what the user gets): %d\n", applied);
    if (providerErrors > 0)
        std::printf("provider errors (excluded): %d\n", providerErrors);
    if (notApplied > 0)
        std::printf("never applied (excluded from quality rate): %d\n", notApplied);
    std::printf("\nof the %d applied patches:\n", applied);
    std::printf("  has Audio Output:            %3d  (%.1f%%)\n", passOutput,
                applied > 0 ? 100.0 * passOutput / applied : 0.0);
    std::printf("  source reaches Audio Output: %3d  (%.1f%%)\n", passConnects,
                applied > 0 ? 100.0 * passConnects / applied : 0.0);
    std::printf("  all params in range:         %3d  (%.1f%%)\n", passParams,
                applied > 0 ? 100.0 * passParams / applied : 0.0);
    std::printf("  ALL THREE (overall pass):    %3d  (%.1f%%)\n", passAll, rate);
    if (timelineMode) {
        std::printf("\ntimelineOps present in response: %d / %d\n", timelineOpsSeen, applied + notApplied);
        std::printf("timelineOps corrupted/rejected:  %3d  (%.1f%%)\n", timelineOpsCorrupted,
                    timelineOpsSeen > 0 ? 100.0 * timelineOpsCorrupted / timelineOpsSeen : 0.0);
    }
    std::printf("===============================================\n");

    if (jsonOut.isNotEmpty()) {
        juce::DynamicObject::Ptr root = new juce::DynamicObject();
        root->setProperty("provider", providerFlag);
        root->setProperty("model", model);
        root->setProperty("runs", runs);
        root->setProperty("mode", modeFlag);
        if (sampling.think.has_value())
            root->setProperty("think", *sampling.think);
        if (sampling.temperature.has_value())
            root->setProperty("temperature", *sampling.temperature);
        if (sampling.seed.has_value())
            root->setProperty("seed", *sampling.seed);
        root->setProperty("applied", applied);
        root->setProperty("passAll", passAll);
        root->setProperty("providerErrors", providerErrors);
        root->setProperty("notApplied", notApplied);
        if (timelineMode) {
            root->setProperty("timelineOpsSeen", timelineOpsSeen);
            root->setProperty("timelineOpsCorrupted", timelineOpsCorrupted);
        }
        root->setProperty("records", records);
        juce::File(jsonOut).replaceWithText(juce::JSON::toString(juce::var(root.get()), true));
        std::printf("wrote %s\n", jsonOut.toRawUTF8());
    }

    return 0;
}
