#include "AIChatComponentPlacement.h"
#include "AI/PlanRejectionReasons.h"
#include "AI/PlanRevert/PlanTrackRename.h"
#include "AIChatComponentEditPlanCard.h"
#include "AIChatComponentEditWatch.h"
#include "SongSession.h"
#include "UserSettings.h"

namespace synth {

// Concern: the choice of where a plan's new part goes, for a chat message and for a song; see
// AIChatComponentPlacement.h.

namespace {

using planplace::Choice;

const juce::String kMarkerStart = "\n<!-- place:";
const juce::String kMarkerEnd = " -->";

constexpr const char* kEffectKeys[] = {"add", "remove", "change"}; // by planplace::Effect

juce::var savedLines(const std::vector<planplace::Line>& lines) {
    juce::Array<juce::var> saved;
    for (const auto& line : lines) {
        juce::Array<juce::var> one;
        one.add(juce::var(kEffectKeys[(int)line.effect]));
        one.add(juce::var(line.text));
        saved.add(juce::var(one));
    }
    return saved;
}

// A chat saved with one sentence here reads back as one "changed" line.
std::vector<planplace::Line> linesFrom(const juce::var& saved) {
    std::vector<planplace::Line> lines;
    if (const auto* all = saved.getArray()) {
        for (const auto& one : *all) {
            auto effect = planplace::Effect::changed;
            for (int i = 0; i < 3; ++i)
                if (one[0].toString() == kEffectKeys[i])
                    effect = (planplace::Effect)i;
            lines.push_back({effect, one[1].toString()});
        }
    } else if (saved.toString().isNotEmpty()) {
        lines.push_back({planplace::Effect::changed, saved.toString()});
    }
    return lines;
}

void take(PlaceState& state, const planplace::Placement& placed) {
    state.asks = placed.asks;
    state.choice = placed.choice;
    state.options = placed.options;
    state.settled = true;
}

juce::String withStop(const juce::String& text) { return text.isEmpty() || text.endsWithChar('.') ? text : text + "."; }

// The song a plan card promises, as the edit plan a build would bring: each part on a new track, playing the sections
// it is in. Only its names and bars matter; the build's own answer is what is applied.
juce::var sketchOf(const songsteps::SongPlan& plan) {
    juce::Array<juce::var> ops;
    for (const auto& track : plan.tracks) {
        auto* add = new juce::DynamicObject();
        add->setProperty("op", "addInstrumentTrack");
        add->setProperty("name", track.name);
        add->setProperty("instrument", track.instrument);
        ops.add(juce::var(add));
    }
    for (const auto& track : plan.tracks) {
        juce::Array<juce::var> clips;
        double beat = 0.0;
        for (const auto& section : plan.sections) {
            const double length = section.bars * 4.0;
            if (track.sections.isEmpty() || track.sections.contains(section.name)) {
                auto* note = new juce::DynamicObject();
                note->setProperty("startBeat", 0);
                note->setProperty("lengthBeats", 1);
                note->setProperty("pitch", 60);
                note->setProperty("velocity", 100);
                auto* clip = new juce::DynamicObject();
                clip->setProperty("startBeat", beat);
                clip->setProperty("lengthBeats", length);
                clip->setProperty("notes", juce::Array<juce::var>{juce::var(note)});
                clips.add(juce::var(clip));
            }
            beat += length;
        }
        auto* place = new juce::DynamicObject();
        place->setProperty("op", "placeClips");
        place->setProperty("track", track.name);
        place->setProperty("clips", clips);
        ops.add(juce::var(place));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty("timelineOps", ops);
    return juce::var(root);
}

planplace::Request songRequestFor(const SongSession& session) {
    planplace::Request request;
    request.song = true;
    request.songBeats = session.reply.plan.totalBars() * 4.0;
    request.words = session.requestText;
    if (session.place != nullptr && session.place->settled)
        request.chosen = session.place->choice;
    return request;
}

} // namespace

// The request this answer is for: the person's last message before it (or the last of all, while it is being added).
juce::String AIChatComponent::Placing::wordsBefore(const MessageData& data) const {
    if (data.place != nullptr && data.place->words.isNotEmpty())
        return data.place->words;
    juce::String words;
    for (const auto& m : chat.messages) {
        if (m.id == data.id)
            break;
        if (m.role == "user" && !m.notice)
            words = m.text;
    }
    return words;
}

ProjectEditResult AIChatComponent::Placing::preview(MessageData& data, const juce::var& plan) const {
    if (data.place == nullptr)
        data.place = std::make_shared<PlaceState>();
    auto& state = *data.place;
    planplace::Request request;
    request.words = wordsBefore(data);
    if (state.settled)
        request.chosen = state.choice;
    else if (data.planApplied)
        request.chosen = Choice::newTrack; // applied before choices were kept: as Apply again has always done
    auto result = chat.aiService.previewProjectEdit(plan, &request);
    if (result.placement == nullptr)
        return result;
    if (data.planApplied) { // what was done stands; the project it is in now has nothing to ask about it
        state.choice = result.placement->choice;
        state.settled = true;
        return result;
    }
    take(state, *result.placement);
    if (result.ok || !state.asks)
        return result;
    // The plan does not run this way (a clip too many, a track that went): the next way that does is offered instead,
    // and the segment says why it is off.
    const auto failed = state.choice;
    for (const auto other : {Choice::newTrack, Choice::merge, Choice::replace}) {
        if (other == failed || !state.options[(size_t)other].available())
            continue;
        request.chosen = other;
        auto next = chat.aiService.previewProjectEdit(plan, &request);
        if (!next.ok || next.placement == nullptr)
            continue;
        take(state, *next.placement);
        state.options[(size_t)failed].whyOff =
            planrejection::couldNot("This plan cannot be placed that way", result.message);
        return next;
    }
    return result;
}

// Arrow keys can step through the choices quickly, so the chat is written once they rest.
void AIChatComponent::Placing::saveSoon(std::int64_t messageId) {
    const auto serial = ++saveSerial_;
    juce::Component::SafePointer<AIChatComponent> safeChat(&chat);
    juce::Timer::callAfterDelay(400, [safeChat, messageId, serial] {
        auto* self = safeChat.getComponent();
        if (self == nullptr || self->placing_->saveSerial_ != serial)
            return;
        for (const auto& data : self->messages)
            if (data.id == messageId) // still this conversation
                return self->saveCurrentConversationLocally();
    });
}

const AIChatComponent::MessageData* AIChatComponent::Placing::pick(std::int64_t messageId, Choice choice) {
    for (auto& data : chat.messages) {
        // A plan the person's own edit put off can still be moved: another place may not need what was edited.
        if (data.id != messageId || data.place == nullptr || data.planApplied ||
            (!data.planOk && !EditWatch::offers(data)) || EditWatch::isRecalculating(data))
            continue;
        if (!data.place->options[(size_t)choice].available())
            return nullptr;
        data.place->choice = choice;
        data.place->picked = true;
        data.planDetails = {};
        const auto plan = juce::JSON::parse(data.planJson);
        chat.attachPlanPreview(data, plan);
        chat.editWatch_->placeChanged(data, plan);
        saveSoon(messageId);
        return &data;
    }
    return nullptr;
}

// A card that showed no choice and meets music by now adds a second track: nothing the person was not asked about is
// cleared.
planplace::Request AIChatComponent::Placing::requestFor(const MessageData& data) const {
    planplace::Request request;
    request.words = wordsBefore(data);
    request.chosen = data.place != nullptr && data.place->asks ? data.place->choice : Choice::newTrack;
    return request;
}

// Worked out again against the project as it is now.
ProjectEditResult AIChatComponent::Placing::apply(MessageData& data) const {
    if (data.place == nullptr)
        data.place = std::make_shared<PlaceState>();
    auto& state = *data.place;
    const auto request = requestFor(data);
    auto result = chat.aiService.applyProjectEdit(juce::JSON::parse(data.planJson), &request);
    if (!result.ok || result.placement == nullptr)
        return result;
    take(state, *result.placement);
    state.resting = state.asks ? result.placement->current().resting : std::vector<planplace::Line>();
    if (!state.resting.empty())
        result.notes.insert(0, planplace::joinedText(state.resting)); // the exported chat says which way it went
    return result;
}

std::pair<ProjectEditResult, juce::String> AIChatComponent::Placing::applyAgain(MessageData& data) const {
    const auto plan = juce::JSON::parse(data.planJson);
    auto& state = data.song != nullptr ? data.song->place : data.place;
    if (state == nullptr)
        state = std::make_shared<PlaceState>();
    planplace::Request request;
    if (data.song != nullptr)
        request = songRequestFor(*data.song);
    request.chosen = state->settled ? state->choice : Choice::newTrack;
    std::vector<juce::String> existing;
    if (const auto* doc = chat.aiService.getTimelineDoc())
        for (const auto& track : doc->getTracks())
            existing.push_back(track.name);
    auto result = chat.aiService.applyProjectEdit(plan, &request);
    if (!result.ok || result.placement == nullptr)
        return {std::move(result), {}};
    const auto& placed = *result.placement;
    take(*state, placed);
    state->resting = placed.asks ? placed.current().resting : std::vector<planplace::Line>();
    juce::String notice;
    if (placed.choice == Choice::newTrack)
        notice = planrevert::addedOnTopNotice(planrevert::renameClashingTracks(plan, existing));
    else if (placed.asks && data.song != nullptr)
        notice = withStop(planplace::joinedText(state->resting)) + " One Undo takes it back.";
    return {std::move(result), notice};
}

void AIChatComponent::Placing::planSong(SongSession& session) const {
    if (session.place == nullptr)
        session.place = std::make_shared<PlaceState>();
    const auto placed = chat.aiService.placementOf(sketchOf(session.reply.plan), songRequestFor(session));
    take(*session.place, placed);
}

void AIChatComponent::Placing::pickSong(size_t index, Choice choice) {
    if (index >= chat.messages.size() || !chat.messages[index].song || chat.messages[index].song->place == nullptr)
        return;
    auto& session = *chat.messages[index].song;
    if (session.phase != SongSession::Phase::ready || !session.place->options[(size_t)choice].available())
        return;
    session.place->choice = choice;
    planSong(session);
    chat.refreshSongBubble(index);
}

std::shared_ptr<const planplace::Request> AIChatComponent::Placing::songRequest(const SongSession& session) {
    auto request = std::make_shared<planplace::Request>(songRequestFor(session));
    // Music that came into the way after the card was drawn was never asked about, so the song goes beside it.
    if (session.place == nullptr || !session.place->asks)
        request->chosen = Choice::newTrack;
    return request;
}

juce::String AIChatComponent::Placing::markerFor(const MessageData& data) {
    const auto& state = data.song != nullptr ? data.song->place : data.place;
    if (state == nullptr || (!state->asks && state->resting.empty()))
        return {};
    auto* saved = new juce::DynamicObject();
    saved->setProperty("choice", planplace::keyOf(state->choice));
    saved->setProperty("did", savedLines(state->resting));
    // Base64, so nothing in a track's name can close the comment.
    return kMarkerStart + juce::Base64::toBase64(juce::JSON::toString(juce::var(saved), true)) + kMarkerEnd;
}

std::shared_ptr<PlaceState> AIChatComponent::Placing::takeMarker(juce::String& content) {
    const int start = content.lastIndexOf(kMarkerStart);
    const int end = start < 0 ? -1 : content.indexOf(start + kMarkerStart.length(), kMarkerEnd);
    if (end < 0)
        return nullptr;
    const auto encoded = content.substring(start + kMarkerStart.length(), end);
    content = content.substring(0, start) + content.substring(end + kMarkerEnd.length());
    juce::MemoryOutputStream decoded;
    if (!juce::Base64::convertFromBase64(decoded, encoded))
        return nullptr;
    const auto saved = juce::JSON::parse(decoded.toUTF8());
    const auto choice = planplace::choiceForKey(saved.getProperty("choice", {}).toString());
    if (!choice)
        return nullptr;
    auto state = std::make_shared<PlaceState>();
    state->choice = *choice;
    state->settled = true;
    state->resting = linesFrom(saved.getProperty("did", {}));
    return state;
}

// -- plans that apply by themselves

// "Apply plans by themselves" (Settings, AI; off to begin with): an edit plan goes into the project as it
// arrives, with Undo on its card (docs/ai/plan-placement.md#plans-that-apply-by-themselves). Only a live answer gets
// here, so a chat opened from History never changes the project.

// Never when the person has something to decide or somebody else already decided: music in the way, a whole song
// (Build spends uses), a refused plan, a plan that uses something the person changed while it was being made, a request
// an outside agent sent (it presses Apply itself).
bool AIChatComponent::Placing::mayApplyByItself(size_t index) const {
    if (index >= chat.messages.size())
        return false;
    const auto& data = chat.messages[index];
    if (data.planJson.isEmpty() || !data.planOk || data.planApplied || data.song != nullptr || data.notice != nullptr)
        return false;
    if ((data.place != nullptr && data.place->asks) || EditWatch::offers(data))
        return false;
    for (size_t i = index; i-- > 0;)
        if (chat.messages[i].role == "user") {
            if (chat.messages[i].fromAgent)
                return false;
            break;
        }
    return !isSongShapedPlan(juce::JSON::parse(data.planJson));
}

void AIChatComponent::Placing::applyByItself(std::optional<size_t> index, bool retrying) {
    auto* settings = chat.appProperties.getUserSettings();
    if (retrying || !index || settings == nullptr || !settings->getBoolValue(kApplyPlansByThemselvesSettingKey, false))
        return;
    if (mayApplyByItself(*index) && chat.applyEditPlan(*index))
        chat.setPlanCardPhase(*index, CardPhase::applied);
}

} // namespace synth
