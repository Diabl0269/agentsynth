// Song steps: the plan request, and the streamed build that ends in an ordinary edit plan. The wire format, the
// events and the build state are in AI/SongSteps; this is only the orchestration, and where the final envelope meets
// the existing preview and apply path (AIIntegrationServiceProjectEdit.cpp).
#include "AI/PlanRevert/PlanRevert.h"
#include "AI/SongSteps/SongChange.h"
#include "AIIntegrationService.h"
#include "AppUndoManager.h"
#include "Music/SongKey.h"

namespace synth {

using songsteps::EventType;

namespace {

constexpr int kStepsVersion = 1;

// The instrument names this app can build, so the service offers only those; an app that sends none keeps the old list.
juce::var buildableInstruments() {
    juce::Array<juce::var> names;
    for (const char* type : TimelineOps::kAuthorableInstrumentTypes)
        names.add(juce::String(type));
    return names;
}

juce::String describeBuildFailure(const AIProvider::AIError& error) {
    const auto& text = error.message;
    return text.startsWith("Error: ") ? text.substring(7) : text;
}

// The envelope with a setSongKey op for the plan's key appended, so the key lands in the build's one undo step.
// Unchanged when the key is unreadable, the envelope already sets one, or this app cannot set it.
juce::var withPlanKey(const juce::var& envelope, const juce::String& planKey, const TimelineOpsHost* host) {
    const auto key = parseKeyText(planKey);
    auto* object = envelope.getDynamicObject();
    if (!key.has_value() || object == nullptr || host == nullptr || !host->canSetSongKey())
        return envelope;
    juce::Array<juce::var> ops;
    if (const auto* existing = object->getProperty("timelineOps").getArray())
        for (const auto& op : *existing) {
            if (op.getProperty("op", {}).toString() == "setSongKey")
                return envelope;
            ops.add(op);
        }
    juce::DynamicObject::Ptr keyOp = new juce::DynamicObject();
    keyOp->setProperty("op", "setSongKey");
    keyOp->setProperty("root", keyRootName(key->rootPitchClass));
    keyOp->setProperty("scale", key->name);
    ops.add(juce::var(keyOp.get()));
    juce::DynamicObject::Ptr copy = new juce::DynamicObject();
    for (const auto& property : object->getProperties())
        copy->setProperty(property.name, property.value);
    copy->setProperty("timelineOps", ops);
    return juce::var(copy.get());
}

// A build's stream, first build or change: whichever of the line handler and the end of the stream sees the terminal
// event first reports, and only once.
struct SongStream {
    AIIntegrationService::SongBuildCallbacks callbacks;
    bool reported = false;
    bool superseded = false;
    std::optional<songsteps::StreamEvent> error;

    void report(const AIIntegrationService::SongBuildOutcome& outcome) {
        if (std::exchange(reported, true))
            return;
        if (callbacks.onFinished)
            callbacks.onFinished(outcome);
    }
};

AIIntegrationService::SongBuildOutcome endedWithoutASong(const SongStream& stream,
                                                         const AIProvider::AIResponse& response) {
    using Kind = AIIntegrationService::SongBuildOutcome::Kind;
    const auto& error = response.error;
    AIIntegrationService::SongBuildOutcome outcome;
    outcome.httpStatus = error.httpStatus;
    outcome.code = error.code;
    if (stream.superseded) {
        outcome.kind = Kind::superseded;
    } else if (stream.error) {
        outcome.kind = Kind::failed;
        outcome.message = stream.error->message;
        outcome.refunded = stream.error->refunded;
    } else if (error.kind == AIProvider::AIErrorKind::Cancelled) {
        outcome.kind = Kind::cancelled;
    } else {
        // Only an error line says uses came back: a dropped connection looks to the server like the app leaving, and
        // leaving keeps them spent.
        const bool quota = error.kind == AIProvider::AIErrorKind::Quota || error.code == "QUOTA_EXCEEDED";
        outcome.kind = error.code == "PLAN_EXPIRED" ? Kind::expired : quota ? Kind::quotaExceeded : Kind::failed;
        outcome.message = response.success ? juce::String("The connection closed before the song was finished.")
                                           : describeBuildFailure(error);
    }
    return outcome;
}

} // namespace

AIProvider::RequestId AIIntegrationService::planSong(const juce::String& text, const juce::String& length,
                                                     const juce::String& detail, const juce::var& previousPlan,
                                                     SongPlanCallback callback) {
    auto fail = [&](AIProvider::AIErrorKind kind, const juce::String& message) {
        SongPlanOutcome outcome;
        outcome.error.kind = kind;
        outcome.error.message = message;
        if (callback)
            callback(outcome);
        return AIProvider::RequestId{};
    };
    if (!provider)
        return fail(AIProvider::AIErrorKind::Schema, "Error: No AI provider selected.");

    juce::DynamicObject::Ptr body = new juce::DynamicObject();
    body->setProperty("userPrompt", text);
    body->setProperty("stepsVersion", kStepsVersion);
    body->setProperty("instruments", buildableInstruments());
    body->setProperty("sounds", true);
    body->setProperty("sections", true);
    if (length.isNotEmpty())
        body->setProperty("length", length);
    if (detail.isNotEmpty())
        body->setProperty("detail", detail);
    if (previousPlan.isObject())
        body->setProperty("previousPlan", previousPlan);
    if (const auto key = songKeyContext(); key.isNotEmpty())
        body->setProperty("songKey", key);
    if (const auto taste = tasteProfileVar(); !taste.isVoid())
        body->setProperty("tasteProfile", taste);
    // Only a new plan carries the melody; a re-plan's server reads it from the previous plan.
    juce::String sentMelodyName;
    std::int64_t sentMelodyClip = 0;
    if (!previousPlan.isObject() && givenMelodySource) {
        if (const auto melody = givenMelodySource()) {
            body->setProperty("melody", melody->toVar());
            sentMelodyName = melody->name;
            sentMelodyClip = melody->clipId;
        }
    }

    juce::WeakReference<AIIntegrationService> weakThis(this);
    return provider->sendRouteRequest(
        "/v1/song/plan", juce::var(body.get()),
        [weakThis, callback, sentMelodyName, sentMelodyClip](const AIProvider::AIResponse& response) {
            SongPlanOutcome outcome;
            outcome.sentMelodyName = sentMelodyName;
            outcome.sentMelodyClip = sentMelodyClip;
            outcome.error = response.error;
            if (response.success) {
                juce::String problem;
                if (songsteps::parsePlanReply(response.content, outcome.reply, problem)) {
                    outcome.kind = SongPlanOutcome::Kind::plan;
                } else {
                    outcome.error.kind = AIProvider::AIErrorKind::Schema;
                    outcome.error.message = "Error: " + problem;
                }
            } else if (response.error.httpStatus == 404) {
                // A service that predates the song routes: remember it and let the caller
                // use project.generate.
                if (auto* self = weakThis.get())
                    self->songRoutesMissing = true;
                outcome.kind = SongPlanOutcome::Kind::unsupported;
            }
            if (callback)
                callback(outcome);
        });
}

juce::var AIIntegrationService::songBuildBody() const {
    juce::DynamicObject::Ptr body = new juce::DynamicObject();
    body->setProperty("stepsVersion", kStepsVersion);
    body->setProperty("instruments", buildableInstruments());
    body->setProperty("sounds", true);
    body->setProperty("sections", true);
    if (const auto taste = tasteProfileVar(); !taste.isVoid())
        body->setProperty("tasteProfile", taste);
    return juce::var(body.get());
}

AIProvider::RequestId AIIntegrationService::buildSong(const juce::String& requestText,
                                                      const songsteps::PlanReply& reply, SongBuildCallbacks callbacks) {
    const auto body = songBuildBody();
    body.getDynamicObject()->setProperty("plan", reply.plan.raw);
    body.getDynamicObject()->setProperty("token", reply.token);
    return streamSong("/v1/song/build", body, reply.plan, requestText, std::move(callbacks));
}

// The server keeps what the first build was asked for with the change, so the id is the whole request.
AIProvider::RequestId AIIntegrationService::buildSongChange(const juce::String& changeId,
                                                            const songsteps::SongPlan& plan,
                                                            const juce::String& requestText,
                                                            SongBuildCallbacks callbacks) {
    juce::DynamicObject::Ptr body = new juce::DynamicObject();
    body->setProperty("changeId", changeId);
    return streamSong("/v1/song/change/build", juce::var(body.get()), plan, requestText, std::move(callbacks));
}

AIProvider::RequestId AIIntegrationService::streamSong(const juce::String& route, const juce::var& body,
                                                       const songsteps::SongPlan& plan, const juce::String& requestText,
                                                       SongBuildCallbacks callbacks) {
    auto stream = std::make_shared<SongStream>();
    stream->callbacks = std::move(callbacks);
    if (!provider) {
        SongBuildOutcome outcome;
        outcome.message = "No AI provider selected.";
        stream->report(outcome);
        return {};
    }
    juce::WeakReference<AIIntegrationService> weakThis(this);
    auto onLine = [weakThis, stream, requestText, title = plan.title, key = plan.key](const juce::String& line) {
        const auto event = songsteps::parseStreamLine(line);
        if (weakThis.get() == nullptr || !event || stream->reported)
            return;
        if (stream->callbacks.onEvent)
            stream->callbacks.onEvent(*event);
        auto* self = weakThis.get();
        if (self == nullptr)
            return;
        if (event->type == EventType::superseded)
            stream->superseded = true;
        else if (event->type == EventType::error)
            stream->error = *event;
        else if (event->type == EventType::done)
            stream->report(self->takeSong(*event, key, title, requestText, stream->callbacks));
    };
    return provider->streamRouteRequest(
        route, body, std::move(onLine),
        [stream](const AIProvider::AIResponse& response) { stream->report(endedWithoutASong(*stream, response)); });
}

// The song has arrived: into the project unless the caller keeps it back or no longer wants it.
AIIntegrationService::SongBuildOutcome AIIntegrationService::takeSong(const songsteps::StreamEvent& done,
                                                                      const juce::String& planKey,
                                                                      const juce::String& title,
                                                                      const juce::String& requestText,
                                                                      const SongBuildCallbacks& callbacks) {
    using Kind = SongBuildOutcome::Kind;
    SongBuildOutcome outcome;
    outcome.done = done;
    const auto arrival = callbacks.onArrival ? callbacks.onArrival() : SongArrival::apply;
    if (arrival == SongArrival::discard) {
        outcome.kind = Kind::superseded;
        return outcome;
    }
    // The envelope the chat keeps is the one applied, key included, so "Apply again" puts in the same song.
    outcome.done.envelope = withPlanKey(done.envelope, planKey, timelineOpsHost);
    if (arrival == SongArrival::hold) {
        outcome.kind = Kind::held;
        return outcome;
    }
    outcome.edit = applyProjectEdit(outcome.done.envelope, callbacks.placement.get());
    outcome.kind = outcome.edit.ok ? Kind::applied : Kind::rejected;
    outcome.message = outcome.edit.message;
    if (outcome.edit.ok)
        rememberSong(requestText, title);
    return outcome;
}

void AIIntegrationService::rememberSong(const juce::String& requestText, const juce::String& title) {
    chatHistory.push_back({"user", requestText});
    chatHistory.push_back({"assistant", "Built the song " + title + "."});
    trimHistory();
}

// A 404 here is a build the server no longer has, never a missing route: only a server that knows the route handed out
// the build id.
AIProvider::RequestId AIIntegrationService::changeSong(
    const juce::String& buildId, const juce::String& text,
    std::function<void(const songsteps::SongChange*, const AIProvider::AIError&)> callback) {
    if (!provider) {
        AIProvider::AIError error;
        error.kind = AIProvider::AIErrorKind::Schema;
        error.message = "Error: No AI provider selected.";
        callback(nullptr, error);
        return {};
    }
    juce::DynamicObject::Ptr body = new juce::DynamicObject();
    body->setProperty("buildId", buildId);
    body->setProperty("userPrompt", text);
    return provider->sendRouteRequest(
        "/v1/song/change", juce::var(body.get()), [callback](const AIProvider::AIResponse& response) {
            auto error = response.error;
            songsteps::SongChange change;
            juce::String problem;
            if (response.success && songsteps::parseSongChange(response.content, change, problem)) {
                callback(&change, error);
                return;
            }
            if (response.success) {
                error.kind = AIProvider::AIErrorKind::Schema;
                error.message = "Error: " + problem;
            }
            callback(nullptr, error);
        });
}

// Both halves (the first song out, the changed one in) run in one undo group and one restore bracket, so there is one
// Cmd+Z and one glide. A song the project refuses puts the first one back inside the same group.
ProjectEditResult AIIntegrationService::replaceSong(const planrevert::PlanSnapshot* backTo, const juce::var& envelope,
                                                    const planplace::Request* placement,
                                                    const juce::String& requestText, const juce::String& title) {
    ProjectEditResult result;
    const auto before = backTo != nullptr ? capturePlanSnapshot() : std::nullopt;
    if (!before) {
        result = applyProjectEdit(envelope, placement);
    } else {
        std::optional<AppUndoManager::ScopedUndoGroup> group;
        if (undoManager != nullptr)
            group.emplace(*undoManager);
        runWithRestoreMotion(/*nodesComeBack=*/false, [&] {
            result = restorePlanSnapshot(*backTo);
            if (!result.ok)
                return;
            result = applyProjectEdit(envelope, placement);
            if (!result.ok)
                restorePlanSnapshot(*before);
        });
    }
    if (result.ok)
        rememberSong(requestText, title);
    return result;
}

} // namespace synth
