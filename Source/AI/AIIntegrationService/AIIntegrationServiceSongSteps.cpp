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

} // namespace

// A build's stream, first build or change: whichever of the line handler and the end of the stream sees the terminal
// event first reports, and only once.
struct AIIntegrationService::SongStream {
    SongBuildCallbacks callbacks;
    bool reported = false;
    bool ended = false; // the request is over: nothing left to close or to look up
    bool superseded = false;
    std::optional<songsteps::StreamEvent> error;
    AIProvider::RequestId id;
    bool named = false;   // the first line, which names the build, has been read
    juce::String buildId; // empty after it = the server cannot be told about this build
    // Set once the build is given up: nothing of the stream is shown from then on.
    bool givenUp = false;
    bool stopped = false; // the server was told, or cannot be: the charge is no longer this stream's business
    SongChargeCallback onCharged;

    void report(const SongBuildOutcome& outcome) {
        if (std::exchange(reported, true))
            return;
        if (callbacks.onFinished)
            callbacks.onFinished(outcome);
    }
    void charge(std::optional<int> uses) {
        if (auto callback = std::exchange(onCharged, nullptr))
            callback(uses);
    }
    SongBuildOutcome endedWithoutASong(const AIProvider::AIResponse& response) const;
};

AIIntegrationService::SongBuildOutcome
AIIntegrationService::SongStream::endedWithoutASong(const AIProvider::AIResponse& response) const {
    using Kind = AIIntegrationService::SongBuildOutcome::Kind;
    const auto& error = response.error;
    AIIntegrationService::SongBuildOutcome outcome;
    outcome.httpStatus = error.httpStatus;
    outcome.code = error.code;
    if (superseded) {
        outcome.kind = Kind::superseded;
    } else if (this->error) {
        outcome.kind = Kind::failed;
        outcome.message = this->error->message;
        outcome.refunded = this->error->refunded;
    } else if (error.kind == AIProvider::AIErrorKind::Cancelled) {
        outcome.kind = Kind::cancelled;
    } else {
        // A request the server refused never built. Anything else that ends here lost a build that may still be
        // running on the server.
        outcome.dropped = error.httpStatus < 400;
        const bool quota = error.kind == AIProvider::AIErrorKind::Quota || error.code == "QUOTA_EXCEEDED";
        outcome.kind = error.code == "PLAN_EXPIRED" ? Kind::expired : quota ? Kind::quotaExceeded : Kind::failed;
        outcome.message = response.success ? juce::String("The connection closed before the song was finished.")
                                           : describeBuildFailure(error);
    }
    return outcome;
}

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
        if (event->type == EventType::steps) {
            stream->named = true;
            stream->buildId = event->buildId;
        } else if (event->type == EventType::superseded)
            stream->superseded = true;
        else if (event->type == EventType::error)
            stream->error = *event;
        if (stream->givenUp) {
            if (event->type == EventType::steps)
                weakThis->stopSongStream(stream);
            return;
        }
        if (stream->callbacks.onEvent)
            stream->callbacks.onEvent(*event);
        auto* self = weakThis.get();
        if (self != nullptr && !stream->givenUp && event->type == EventType::done)
            stream->report(self->takeSong(*event, key, title, requestText, stream->callbacks));
    };
    auto onEnd = [weakThis, stream](const AIProvider::AIResponse& response) {
        stream->ended = true;
        auto* self = weakThis.get();
        if (self != nullptr)
            self->songStreams.erase(stream->id.value);
        if (stream->givenUp) {
            // Ended before the build could be told: nothing was taken when the server refused it or gave it back.
            if (!std::exchange(stream->stopped, true)) {
                const bool nothing = response.error.httpStatus >= 400 || (stream->error && stream->error->refunded);
                stream->charge(nothing ? std::optional<int>(0) : std::nullopt);
            }
            SongBuildOutcome outcome;
            outcome.kind = SongBuildOutcome::Kind::cancelled;
            stream->report(outcome);
            return;
        }
        if (stream->reported)
            return;
        const auto outcome = stream->endedWithoutASong(response);
        stream->report(outcome);
        if (!outcome.dropped || self == nullptr || weakThis.get() == nullptr)
            return;
        // The server would go on building, and charging for, a song nobody receives.
        if (stream->buildId.isNotEmpty())
            self->sendSongCancel(stream->buildId, stream->callbacks.onDroppedCharge);
        else if (stream->callbacks.onDroppedCharge)
            stream->callbacks.onDroppedCharge(std::nullopt);
    };
    const auto id = provider->streamRouteRequest(route, body, std::move(onLine), std::move(onEnd));
    stream->id = id;
    if (!stream->ended && id.value != 0)
        songStreams[id.value] = stream;
    return id;
}

void AIIntegrationService::cancelSongBuild(AIProvider::RequestId id, SongChargeCallback onCharged) {
    const auto found = songStreams.find(id.value);
    const auto stream = found != songStreams.end() ? found->second.lock() : nullptr;
    if (stream == nullptr || stream->reported || stream->givenUp) {
        cancelRequest(id);
        if (onCharged)
            onCharged(std::nullopt);
        return;
    }
    stream->givenUp = true;
    stream->onCharged = std::move(onCharged);
    if (stream->named)
        stopSongStream(stream);
}

// Tells the server about a given-up build that has sent its first line, and only then closes the stream.
void AIIntegrationService::stopSongStream(const std::shared_ptr<SongStream>& stream) {
    if (std::exchange(stream->stopped, true))
        return;
    if (stream->buildId.isNotEmpty())
        sendSongCancel(stream->buildId, std::exchange(stream->onCharged, nullptr));
    else
        stream->charge(std::nullopt);
    cancelRequest(stream->id);
}

void AIIntegrationService::sendSongCancel(const juce::String& buildId, SongChargeCallback onCharged) {
    if (!provider) {
        if (onCharged)
            onCharged(std::nullopt);
        return;
    }
    juce::DynamicObject::Ptr body = new juce::DynamicObject();
    body->setProperty("buildId", buildId);
    juce::WeakReference<AIIntegrationService> weakThis(this);
    provider->sendRouteRequest(
        "/v1/song/build/cancel", juce::var(body.get()), [weakThis, onCharged](const AIProvider::AIResponse& response) {
            if (weakThis.get() != nullptr && onCharged)
                onCharged(response.success ? songsteps::parseCancelCharge(response.content) : std::nullopt);
        });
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
