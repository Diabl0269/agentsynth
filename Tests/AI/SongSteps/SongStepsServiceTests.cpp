// The song steps through AIIntegrationService with a scripted provider: plan, then build with the final envelope
// applied as the existing edit plan, plus the silent fallback when the service has no song routes.
#include "../AIIntegrationService/PlanFakeHost.h"
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/KnowledgeStore.h"
#include "AI/PatchEval.h"
#include "AI/PlanRevert/PlanRevert.h"
#include "AI/SongSteps/SongChange.h"
#include "Music/SongKey.h"
#include "Timeline/ArrangementContext.h"
#include <gtest/gtest.h>

namespace synth {

namespace {

const char* kPlanData = R"({"plan":{"title":"Dark drum and bass","bpm":174,"key":"A minor","special":"",
    "sections":[{"name":"Intro","bars":16,"energy":1,"chords":"Am","description":"pad"}],
    "tracks":[{"name":"Kit","role":"drums","instrument":"Drum Kit","sound":"punchy","sections":["Intro"]}],"lanes":[]},
    "price":{"units":3,"estimatedUsd":0.01},"steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"}],"token":"tok"})";

const char* kEnvelope = R"({"mode":"merge","nodes":[{"id":1,"type":"Oscillator"},{"id":2,"type":"Audio Output"}],
    "connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0}]})";

class SongProvider : public AIProvider {
public:
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        return {};
    }
    RequestId sendRouteRequest(const juce::String& route, const juce::var& body, CompletionCallback cb) override {
        routes.push_back(route);
        lastPlanBody = body;
        AIResponse response;
        if (route == "/v1/song/change") {
            response = changeAnswer;
            cb(response);
            return {3};
        }
        response.success = planStatus == 200;
        response.content = kPlanData;
        response.error.httpStatus = planStatus == 200 ? 0 : planStatus;
        response.error.kind = planStatus == 200 ? AIErrorKind::None : AIErrorKind::Schema;
        cb(response);
        return {1};
    }
    RequestId streamRouteRequest(const juce::String& route, const juce::var& body, StreamLineCallback onLine,
                                 CompletionCallback onFinished) override {
        routes.push_back(route);
        lastBuildBody = body;
        for (const auto& line : lines)
            onLine(line);
        AIResponse response;
        response.success = finish.success;
        response.error = finish.error;
        onFinished(response);
        return {2};
    }
    void cancel(RequestId id) override { cancelled.push_back(id.value); }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> cb) override { cb({}, true); }
    void setModel(const juce::String&) override {}
    juce::String getCurrentModel() const override { return {}; }
    void setRequestTimeoutMs(int) override {}
    int getRequestTimeoutMs() const override { return 1000; }
    juce::String getProviderName() const override { return "SongProvider"; }
    bool isHosted() const override { return true; }

    int planStatus = 200;
    std::vector<juce::String> lines;
    AIResponse finish{true, {}, {}, {}, {}, {}};
    AIResponse changeAnswer{true, {}, {}, {}, {}, {}};
    std::vector<juce::String> routes;
    juce::var lastPlanBody, lastBuildBody;
    std::vector<uint64_t> cancelled;
};

class SongStepsServiceTest : public ::testing::Test {
protected:
    void SetUp() override {
        graph = std::make_unique<juce::AudioProcessorGraph>();
        service = std::make_unique<AIIntegrationService>(*graph);
        auto owned = std::make_unique<SongProvider>();
        provider = owned.get();
        service->setProvider(std::move(owned));
    }

    songsteps::PlanReply plan() {
        songsteps::PlanReply reply;
        juce::String error;
        EXPECT_TRUE(songsteps::parsePlanReply(kPlanData, reply, error)) << error;
        return reply;
    }

    AIIntegrationService::SongBuildOutcome build() {
        AIIntegrationService::SongBuildOutcome outcome;
        int finished = 0;
        AIIntegrationService::SongBuildCallbacks callbacks;
        callbacks.onEvent = [this](const songsteps::StreamEvent& e) { events.push_back(e); };
        callbacks.onFinished = [&](const AIIntegrationService::SongBuildOutcome& o) {
            outcome = o;
            ++finished;
        };
        service->buildSong("dark drum and bass", plan(), callbacks);
        EXPECT_EQ(finished, 1) << "the build finishes exactly once";
        return outcome;
    }

    static juce::String doneLine() {
        return juce::String(R"({"type":"done","envelope":)") + kEnvelope +
               R"(,"notes":[],"summary":{"tracks":1,"sections":1,"bars":16,"seconds":22}})";
    }

    std::unique_ptr<juce::AudioProcessorGraph> graph;
    std::unique_ptr<AIIntegrationService> service;
    SongProvider* provider = nullptr;
    std::vector<songsteps::StreamEvent> events;
};

} // namespace

TEST_F(SongStepsServiceTest, PlanThenBuildHappyPathAppliesTheEnvelopeAndKeepsTheRoutesAndToken) {
    EXPECT_TRUE(service->canPlanSongs());
    AIIntegrationService::SongPlanOutcome planned;
    service->planSong("dark drum and bass", "medium", "full", {}, [&](const auto& o) { planned = o; });
    ASSERT_EQ(planned.kind, AIIntegrationService::SongPlanOutcome::Kind::plan);
    EXPECT_EQ(planned.reply.units, 3);
    EXPECT_EQ(provider->routes[0], juce::String("/v1/song/plan"));
    EXPECT_EQ(provider->lastPlanBody["userPrompt"].toString(), juce::String("dark drum and bass"));
    EXPECT_EQ(provider->lastPlanBody["length"].toString(), juce::String("medium"));
    EXPECT_EQ(provider->lastPlanBody["detail"].toString(), juce::String("full"));
    EXPECT_EQ((int)provider->lastPlanBody["stepsVersion"], 1);
    EXPECT_FALSE(provider->lastPlanBody.hasProperty("previousPlan"));
    // The instruments this app can build, so the service offers only those.
    ASSERT_TRUE(provider->lastPlanBody["instruments"].isArray());
    EXPECT_TRUE(provider->lastPlanBody["instruments"].getArray()->contains(juce::var("Noise")));
    EXPECT_TRUE((bool)provider->lastPlanBody["sounds"]) << "the plan may name core pack instruments";
    EXPECT_FALSE(provider->lastPlanBody.hasProperty("midiCcMorph3d")) << "a project.generate field only";
    EXPECT_TRUE((bool)provider->lastPlanBody["sections"]) << "the song may arrive as real sections";

    provider->lines = {R"({"type":"steps","steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"}]})",
                       R"({"type":"step","id":"track:Kit","status":"running"})",
                       "not json",
                       R"({"type":"ping"})",
                       R"({"type":"step","id":"track:Kit","status":"done","ms":5})",
                       doneLine()};
    const auto outcome = build();

    EXPECT_EQ(outcome.kind, AIIntegrationService::SongBuildOutcome::Kind::applied) << outcome.message;
    EXPECT_TRUE(outcome.edit.ok);
    EXPECT_EQ(events.size(), 5u) << "the malformed line is dropped, the rest are forwarded in order";
    EXPECT_EQ(events.back().type, songsteps::EventType::done);
    EXPECT_EQ(provider->routes[1], juce::String("/v1/song/build"));
    ASSERT_TRUE(provider->lastBuildBody["instruments"].isArray());
    EXPECT_TRUE(provider->lastBuildBody["instruments"].getArray()->contains(juce::var("Noise")));
    EXPECT_TRUE((bool)provider->lastBuildBody["sounds"]) << "the build may carry a sound per instrument track";
    EXPECT_TRUE((bool)provider->lastBuildBody["sections"]) << "the build may make and place sections";
    EXPECT_EQ(provider->lastBuildBody["token"].toString(), juce::String("tok"));
    EXPECT_EQ(provider->lastBuildBody["plan"]["title"].toString(), juce::String("Dark drum and bass"));
    EXPECT_EQ(graph->getNumNodes(), 2) << "the envelope went through the ordinary apply path";
    ASSERT_GE(service->getHistory().size(), 2u);
    EXPECT_EQ(service->getHistory().back().role, juce::String("assistant"));
}

TEST_F(SongStepsServiceTest, PlanAndBuildBodiesCarryTheKnowledgeLinesAsTasteProfile) {
    service->setKnowledgeSource([] { return juce::StringArray{"Slow, dark pads", "No distortion"}; });
    service->planSong("dark drum and bass", "", "", {}, [](const auto&) {});
    const auto* planList = provider->lastPlanBody["tasteProfile"].getArray();
    ASSERT_NE(planList, nullptr);
    ASSERT_EQ(planList->size(), 2);
    EXPECT_EQ((*planList)[0].toString(), juce::String("Slow, dark pads"));
    provider->lines = {doneLine()};
    build();
    const auto* buildList = provider->lastBuildBody["tasteProfile"].getArray();
    ASSERT_NE(buildList, nullptr);
    ASSERT_EQ(buildList->size(), 2);
    EXPECT_EQ((*buildList)[1].toString(), juce::String("No distortion"));
}

TEST_F(SongStepsServiceTest, PlanAndBuildBodiesOmitTasteProfileWithNoLines) {
    service->setKnowledgeSource([] { return juce::StringArray(); });
    service->planSong("dark drum and bass", "", "", {}, [](const auto&) {});
    EXPECT_FALSE(provider->lastPlanBody.hasProperty("tasteProfile"));
    provider->lines = {doneLine()};
    build();
    EXPECT_FALSE(provider->lastBuildBody.hasProperty("tasteProfile"));
}

TEST_F(SongStepsServiceTest, ARePlanSendsThePreviousPlanAsAChangeRequest) {
    service->planSong("fewer tracks", "", "light", plan().plan.raw, [](const auto&) {});
    EXPECT_TRUE(provider->lastPlanBody["previousPlan"].isObject());
    EXPECT_FALSE(provider->lastPlanBody.hasProperty("length"));
}

TEST_F(SongStepsServiceTest, ThePlanRequestCarriesTheSongKeyOnlyWhenTheProjectHasOne) {
    TimelineDoc doc;
    TransportService transport;
    service->setTimelineContext(&doc, &transport);
    service->planSong("a song", "", "", {}, [](const auto&) {});
    EXPECT_FALSE(provider->lastPlanBody.hasProperty("songKey"));

    transport.setSongKey(makeScale(4, scalePresetIndex("Natural Minor")));
    service->planSong("a song", "", "", {}, [](const auto&) {});
    EXPECT_EQ(provider->lastPlanBody["songKey"].toString(), juce::String("E Natural Minor (E F# G A B C D)"));
}

TEST_F(SongStepsServiceTest, ANewPlanRequestCarriesTheGivenMelodyAndTheOutcomeNamesIt) {
    service->setGivenMelodySource(
        [] { return songsteps::givenMelodyFromNotes("Hum melody", {{0.0, 0.5, 64, 100, false}}, 4.0, 120.0); });
    AIIntegrationService::SongPlanOutcome outcome;
    service->planSong("a song", "", "", {}, [&](const auto& o) { outcome = o; });
    const auto melody = provider->lastPlanBody["melody"];
    ASSERT_TRUE(melody.isObject());
    EXPECT_EQ(melody["name"].toString(), juce::String("Hum melody"));
    EXPECT_EQ((int)melody["bars"], 1);
    EXPECT_EQ(melody["notes"].toString(), juce::String("0:0.5:64:100"));
    EXPECT_EQ((double)melody["bpm"], 120.0);
    EXPECT_EQ(outcome.sentMelodyName, juce::String("Hum melody"));
}

TEST_F(SongStepsServiceTest, AReplanNeverCarriesTheMelodyAndNoSourceOrNoMelodySendsNone) {
    service->planSong("a song", "", "", {}, [](const auto&) {});
    EXPECT_FALSE(provider->lastPlanBody.hasProperty("melody")) << "no source";

    service->setGivenMelodySource(
        [] { return songsteps::givenMelodyFromNotes("Hum", {{0, 1, 60, 100, false}}, 4.0, 120.0); });
    AIIntegrationService::SongPlanOutcome outcome;
    service->planSong("a song", "", "", plan().plan.raw, [&](const auto& o) { outcome = o; });
    EXPECT_FALSE(provider->lastPlanBody.hasProperty("melody"));
    EXPECT_TRUE(outcome.sentMelodyName.isEmpty());

    service->setGivenMelodySource([]() -> std::optional<songsteps::GivenMelody> { return std::nullopt; });
    service->planSong("a song", "", "", {}, [](const auto&) {});
    EXPECT_FALSE(provider->lastPlanBody.hasProperty("melody"));
}

TEST_F(SongStepsServiceTest, TheBuildSetsTheKeyFromThePlanThroughASingleSetSongKeyOp) {
    TimelineDoc doc;
    PlanFakeHost host(doc, *graph);
    service->setTimelineContext(&doc, nullptr);
    service->setTimelineOpsHost(&host);
    provider->lines = {doneLine()};
    EXPECT_EQ(build().kind, AIIntegrationService::SongBuildOutcome::Kind::applied);
    ASSERT_EQ(host.songKeys.size(), 1u);
    EXPECT_TRUE(sameKey(host.songKeys[0], makeScale(9, scalePresetIndex("Natural Minor")))) << "the plan says A minor";
}

TEST_F(SongStepsServiceTest, ABuildWhoseEnvelopeAlreadySetsAKeyKeepsThatKey) {
    TimelineDoc doc;
    PlanFakeHost host(doc, *graph);
    service->setTimelineContext(&doc, nullptr);
    service->setTimelineOpsHost(&host);
    provider->lines = {
        R"({"type":"done","envelope":{"mode":"merge","nodes":[],"timelineOps":[{"op":"setSongKey","root":"D","scale":"Dorian"}]},"notes":[]})"};
    EXPECT_EQ(build().kind, AIIntegrationService::SongBuildOutcome::Kind::applied);
    ASSERT_EQ(host.songKeys.size(), 1u);
    EXPECT_TRUE(sameKey(host.songKeys[0], makeScale(2, scalePresetIndex("Dorian"))));
}

TEST_F(SongStepsServiceTest, ABuildEnvelopeWithSectionOpsArrivesAsRealSectionsInOneUndoStep) {
    TimelineDoc doc;
    PlanFakeHost host(doc, *graph);
    service->setTimelineContext(&doc, nullptr);
    service->setTimelineOpsHost(&host);
    provider->lines = {
        R"({"type":"done","envelope":{"mode":"merge","nodes":[],"timelineOps":[
            {"op":"setTempo","bpm":120},
            {"op":"addTrack","kind":"midi","name":"Lead"},
            {"op":"placeClips","track":"Lead","clips":[{"startBeat":0,"lengthBeats":8,"name":"Hook",
              "notes":[{"startBeat":0,"lengthBeats":1,"pitch":60,"velocity":100}]},
              {"startBeat":8,"lengthBeats":8,"name":"Tail",
              "notes":[{"startBeat":0,"lengthBeats":1,"pitch":65,"velocity":100}]}]},
            {"op":"makeSection","name":"Intro","startBeat":0,"endBeat":8},
            {"op":"makeSection","name":"Verse","startBeat":8,"endBeat":16},
            {"op":"placeSection","name":"Intro","beat":16}]},"notes":[]})"};
    const auto outcome = build();
    ASSERT_EQ(outcome.kind, AIIntegrationService::SongBuildOutcome::Kind::applied) << outcome.message;
    ASSERT_EQ(doc.getSections().size(), 2u);
    EXPECT_EQ(doc.getSections()[0].name, juce::String("Intro"));
    ASSERT_EQ(doc.getPlacements().size(), 3u);
    EXPECT_DOUBLE_EQ(doc.getPlacements()[2].startBeat, 16.0);
    ASSERT_EQ(doc.getTracks().size(), 1u);
    EXPECT_EQ(doc.getTracks()[0].clips.size(), 3u) << "the repeat plays the Intro's clip again";
    EXPECT_TRUE(doc.getMarkers().empty()) << "sections replace the markers";
}

TEST_F(SongStepsServiceTest, AnUnreadablePlanKeyLeavesTheKeyAlone) {
    TimelineDoc doc;
    PlanFakeHost host(doc, *graph);
    service->setTimelineContext(&doc, nullptr);
    service->setTimelineOpsHost(&host);
    auto reply = plan();
    reply.plan.key = "something odd";
    provider->lines = {doneLine()};
    AIIntegrationService::SongBuildCallbacks callbacks;
    AIIntegrationService::SongBuildOutcome outcome;
    callbacks.onFinished = [&](const auto& o) { outcome = o; };
    service->buildSong("x", reply, callbacks);
    EXPECT_EQ(outcome.kind, AIIntegrationService::SongBuildOutcome::Kind::applied) << outcome.message;
    EXPECT_TRUE(host.songKeys.empty());
}

TEST_F(SongStepsServiceTest, A404OnPlanMeansUnsupportedAndStopsOfferingSongs) {
    provider->planStatus = 404;
    AIIntegrationService::SongPlanOutcome planned;
    service->planSong("a song", "", "", {}, [&](const auto& o) { planned = o; });
    EXPECT_EQ(planned.kind, AIIntegrationService::SongPlanOutcome::Kind::unsupported);
    EXPECT_FALSE(service->canPlanSongs()) << "later requests go straight to project.generate";
}

TEST_F(SongStepsServiceTest, AnotherFailureOnPlanIsReportedAsFailedAndSongsStayAvailable) {
    provider->planStatus = 502;
    AIIntegrationService::SongPlanOutcome planned;
    service->planSong("a song", "", "", {}, [&](const auto& o) { planned = o; });
    EXPECT_EQ(planned.kind, AIIntegrationService::SongPlanOutcome::Kind::failed);
    EXPECT_TRUE(service->canPlanSongs());
}

TEST_F(SongStepsServiceTest, AnErrorLineEndsTheBuildAsFailedWithTheRefund) {
    provider->lines = {R"({"type":"error","message":"The build failed","refunded":true})"};
    const auto outcome = build();
    EXPECT_EQ(outcome.kind, AIIntegrationService::SongBuildOutcome::Kind::failed);
    EXPECT_TRUE(outcome.refunded);
    EXPECT_EQ(outcome.message, juce::String("The build failed"));
    EXPECT_EQ(graph->getNumNodes(), 0);
}

// A dropped connection is the app leaving, to the server: the uses stay spent, so nothing may say they came back.
TEST_F(SongStepsServiceTest, AStreamThatEndsWithoutAFinalLineIsAFailureThatPromisesNoRefund) {
    provider->lines = {R"({"type":"step","id":"track:Kit","status":"running"})"};
    const auto outcome = build();
    EXPECT_EQ(outcome.kind, AIIntegrationService::SongBuildOutcome::Kind::failed);
    EXPECT_FALSE(outcome.refunded);
}

TEST_F(SongStepsServiceTest, ExpiredQuotaAndCancelledHaveTheirOwnOutcomes) {
    provider->finish.success = false;
    provider->finish.error.code = "PLAN_EXPIRED";
    provider->finish.error.message = "Error: That plan has expired.";
    EXPECT_EQ(build().kind, AIIntegrationService::SongBuildOutcome::Kind::expired);

    provider->finish.error = {};
    provider->finish.error.kind = AIProvider::AIErrorKind::Quota;
    provider->finish.error.message = "Out of uses.";
    const auto quota = build();
    EXPECT_EQ(quota.kind, AIIntegrationService::SongBuildOutcome::Kind::quotaExceeded);
    EXPECT_EQ(quota.message, juce::String("Out of uses."));

    provider->finish.error = {};
    provider->finish.error.kind = AIProvider::AIErrorKind::Cancelled;
    EXPECT_EQ(build().kind, AIIntegrationService::SongBuildOutcome::Kind::cancelled);
}

TEST_F(SongStepsServiceTest, ADoneEnvelopeTheAppRefusesIsRejectedNotAppliedAndTheModelStillSawDone) {
    provider->lines = {
        R"({"type":"done","envelope":{"mode":"merge","nodes":[{"id":1,"type":"NoSuchModule"}]},"notes":[]})"};
    const auto outcome = build();
    EXPECT_EQ(outcome.kind, AIIntegrationService::SongBuildOutcome::Kind::rejected);
    EXPECT_FALSE(outcome.message.isEmpty());
    EXPECT_EQ(graph->getNumNodes(), 0);
}

TEST_F(SongStepsServiceTest, ALocalProviderDoesNotOfferSongSteps) {
    class Local : public SongProvider {
    public:
        bool isHosted() const override { return false; }
    };
    service->setProvider(std::make_unique<Local>());
    EXPECT_FALSE(service->canPlanSongs());
}

// A Knowledge note's words ride on the plan and the build; the reason it rests on never does.
TEST_F(SongStepsServiceTest, KnowledgeReasonsAreNeverInThePlanOrBuildBody) {
    KnowledgeStore store;
    knowledge::Note note;
    note.text = "Slow, dark pads";
    note.why = "SECRET reason";
    store.importNotes({note});
    service->setKnowledgeSource([&store] { return store.linesToSend(); });
    provider->lines = {doneLine()};
    service->planSong("dark drum and bass", {}, {}, {}, [](const auto&) {});
    build();
    for (const auto& body : {provider->lastPlanBody, provider->lastBuildBody}) {
        const auto json = juce::JSON::toString(body);
        EXPECT_TRUE(json.contains("Slow, dark pads")) << json;
        EXPECT_FALSE(json.contains("SECRET")) << json;
    }
}

namespace {

const char* kChangeData = R"({"changeId":"c9","changesNothing":false,"removed":["Keys"],"added":[],
    "redone":{"notes":["Kit"],"sounds":[],"automation":false},"kept":{"notes":[],"sounds":["Kit"],"automation":true},
    "sections":{"removed":[],"added":[],"changed":[]},"tempo":null,"key":null,"price":{"units":2,"estimatedUsd":0.01},
    "planCharged":0,"plan":{"title":"Darker","bpm":174,"key":"C major",
    "sections":[{"name":"Drop","bars":8,"energy":4}],"tracks":[{"name":"Kit","role":"drums"}]},"steps":[]})";

// One MIDI track of this name with one note, and an oscillator: a song small enough to compare whole.
juce::var songWithTrack(const juce::String& name) {
    return juce::JSON::parse(R"({"mode":"merge","nodes":[],"timelineOps":[{"op":"addTrack","kind":"midi","name":")" +
                             name + R"("},{"op":"placeClips","track":")" + name +
                             R"(","clips":[{"startBeat":0,"lengthBeats":4,"name":"A","notes":[
                             {"startBeat":0,"lengthBeats":1,"pitch":60,"velocity":100}]}]}]})");
}

juce::StringArray trackNames(const TimelineDoc& doc) {
    juce::StringArray names;
    for (const auto& track : doc.getTracks())
        names.add(track.name);
    return names;
}

} // namespace

TEST_F(SongStepsServiceTest, AChangeAsksWithTheBuildIdAndSpendsNothing) {
    provider->changeAnswer.content = kChangeData;
    std::optional<songsteps::SongChange> answer;
    service->changeSong("b1", "no keys", [&](const songsteps::SongChange* change, const AIProvider::AIError&) {
        if (change != nullptr)
            answer = *change;
    });
    EXPECT_EQ(provider->routes, std::vector<juce::String>{"/v1/song/change"}) << "no build is asked for";
    EXPECT_EQ(provider->lastPlanBody["buildId"].toString(), juce::String("b1"));
    EXPECT_EQ(provider->lastPlanBody["userPrompt"].toString(), juce::String("no keys"));
    ASSERT_TRUE(answer.has_value());
    EXPECT_EQ(answer->changeId, juce::String("c9"));
    EXPECT_EQ(answer->units, 2);
}

TEST_F(SongStepsServiceTest, ARefusedChangeCarriesTheCodeAndA404NeverHidesTheSongRoutes) {
    provider->changeAnswer.success = false;
    provider->changeAnswer.error.kind = AIProvider::AIErrorKind::Schema;
    provider->changeAnswer.error.httpStatus = 404;
    provider->changeAnswer.error.code = "BUILD_NOT_FOUND";
    AIProvider::AIError refused;
    service->changeSong("b1", "no keys", [&](const songsteps::SongChange* change, const AIProvider::AIError& error) {
        EXPECT_EQ(change, nullptr);
        refused = error;
    });
    EXPECT_EQ(refused.httpStatus, 404);
    EXPECT_EQ(refused.code, juce::String("BUILD_NOT_FOUND"));
    EXPECT_TRUE(service->canPlanSongs()) << "a build the server forgot is not a server without songs";
}

TEST_F(SongStepsServiceTest, AnUnreadableChangeAnswerIsAFailureNotAFreeChange) {
    provider->changeAnswer.content = R"({"changeId":"c9","changesNothing":false})";
    bool failed = false;
    service->changeSong("b1", "x", [&](const songsteps::SongChange* change, const AIProvider::AIError& error) {
        failed = change == nullptr && error.kind == AIProvider::AIErrorKind::Schema;
    });
    EXPECT_TRUE(failed);
}

TEST_F(SongStepsServiceTest, AChangeBuildSendsOnlyItsIdAndAppliesWithTheChangedKey) {
    TimelineDoc doc;
    PlanFakeHost host(doc, *graph);
    service->setTimelineContext(&doc, nullptr);
    service->setTimelineOpsHost(&host);
    provider->lines = {doneLine()};
    auto changed = plan().plan;
    changed.key = "C major";
    AIIntegrationService::SongBuildOutcome outcome;
    AIIntegrationService::SongBuildCallbacks callbacks;
    callbacks.onFinished = [&](const auto& o) { outcome = o; };
    service->buildSongChange("c9", changed, "no keys", callbacks);
    EXPECT_EQ(provider->routes.back(), juce::String("/v1/song/change/build"));
    EXPECT_EQ(provider->lastBuildBody["changeId"].toString(), juce::String("c9"));
    EXPECT_FALSE(provider->lastBuildBody.hasProperty("plan"));
    EXPECT_EQ(outcome.kind, AIIntegrationService::SongBuildOutcome::Kind::applied) << outcome.message;
    ASSERT_EQ(host.songKeys.size(), 1u);
    EXPECT_TRUE(sameKey(host.songKeys[0], makeScale(0, scalePresetIndex("Major"))));
}

TEST_F(SongStepsServiceTest, ASupersededStreamEndsAsSupersededAndNeverAsAFailure) {
    provider->lines = {R"({"type":"steps","buildId":"b1","steps":[]})", R"({"type":"superseded"})"};
    const auto outcome = build();
    EXPECT_EQ(outcome.kind, AIIntegrationService::SongBuildOutcome::Kind::superseded);
    EXPECT_EQ(graph->getNumNodes(), 0);
}

TEST_F(SongStepsServiceTest, AnArrivingSongIsHeldOrDroppedWhenTheCallerSaysSo) {
    provider->lines = {doneLine()};
    using Arrival = AIIntegrationService::SongArrival;
    using Kind = AIIntegrationService::SongBuildOutcome::Kind;
    for (const auto& [arrival, kind] : {std::pair{Arrival::hold, Kind::held}, {Arrival::discard, Kind::superseded}}) {
        AIIntegrationService::SongBuildOutcome outcome;
        AIIntegrationService::SongBuildCallbacks callbacks;
        callbacks.onArrival = [arrival = arrival] { return arrival; };
        callbacks.onFinished = [&](const auto& o) { outcome = o; };
        service->buildSong("x", plan(), callbacks);
        EXPECT_EQ(outcome.kind, kind);
        EXPECT_EQ(graph->getNumNodes(), 0) << "nothing reaches the project";
        EXPECT_EQ(outcome.done.envelope.isObject(), true) << "the song is kept for the caller";
    }
}

TEST_F(SongStepsServiceTest, ReplacingASongIsOneUndoStepBackToTheFirstOne) {
    TimelineDoc doc;
    PlanFakeHost host(doc, *graph);
    service->setTimelineContext(&doc, nullptr);
    service->setTimelineOpsHost(&host);
    service->setUndoManager(&host.undo);
    const auto empty = service->capturePlanSnapshot();
    ASSERT_TRUE(empty.has_value());
    ASSERT_TRUE(service->applyProjectEdit(songWithTrack("First")).ok);
    ASSERT_EQ(trackNames(doc), juce::StringArray("First"));

    const auto result = service->replaceSong(&*empty, songWithTrack("Second"), nullptr, "darker", "Second song");
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_EQ(trackNames(doc), juce::StringArray("Second"));
    EXPECT_EQ(service->getHistory().back().content, juce::String("Built the song Second song."));
    host.undo.undo();
    EXPECT_EQ(trackNames(doc), juce::StringArray("First")) << "one Cmd+Z brings the first song back whole";
    host.undo.undo();
    EXPECT_TRUE(trackNames(doc).isEmpty());
}

TEST_F(SongStepsServiceTest, ARefusedReplacementLeavesTheFirstSongInTheProject) {
    TimelineDoc doc;
    PlanFakeHost host(doc, *graph);
    service->setTimelineContext(&doc, nullptr);
    service->setTimelineOpsHost(&host);
    service->setUndoManager(&host.undo);
    const auto empty = service->capturePlanSnapshot();
    ASSERT_TRUE(service->applyProjectEdit(songWithTrack("First")).ok);
    const auto turns = service->getHistory().size();
    const auto broken = juce::JSON::parse(R"({"mode":"merge","nodes":[{"id":1,"type":"NoSuchModule"}]})");
    EXPECT_FALSE(service->replaceSong(&*empty, broken, nullptr, "darker", "x").ok);
    EXPECT_EQ(trackNames(doc), juce::StringArray("First"));
    EXPECT_EQ(service->getHistory().size(), turns) << "a song that was never put in is not remembered as built";
}

} // namespace synth
