#include "AI/SongSteps/SongDetailsText.h"
#include "AIChatComponent.h"

namespace synth {

// Concern: a built song kept with the chat (docs/ai/song-steps.md#apply-again). The edit plan is already saved with the
// message; the marker adds what the song card shows, and "Apply again" applies that plan with no request.

namespace {
const juce::String kSongMarkerStart = "\n<!-- built-song:";
const juce::String kSongMarkerEnd = " -->";
} // namespace

juce::String AIChatComponent::songMarkerFor(const MessageData& data) {
    if (!data.song || !data.song->canApplyAgain)
        return {};
    auto* saved = new juce::DynamicObject();
    saved->setProperty("plan", data.song->reply.plan.raw);
    saved->setProperty("details", data.song->detailsText);
    saved->setProperty("detailsRows", data.song->details);
    saved->setProperty("melodyClip", (juce::int64)data.song->sentMelodyClip);
    saved->setProperty("melodyName", data.song->sentMelodyName);
    // Base64, so nothing in a title or a description can close the comment or a code fence.
    return kSongMarkerStart + juce::Base64::toBase64(juce::JSON::toString(juce::var(saved), true)) + kSongMarkerEnd;
}

juce::var AIChatComponent::takeSongMarker(juce::String& content) {
    const int start = content.lastIndexOf(kSongMarkerStart);
    if (start < 0)
        return {};
    const int end = content.indexOf(start + kSongMarkerStart.length(), kSongMarkerEnd);
    if (end < 0)
        return {};
    const auto encoded = content.substring(start + kSongMarkerStart.length(), end);
    content = content.substring(0, start) + content.substring(end + kSongMarkerEnd.length());
    juce::MemoryOutputStream decoded;
    if (!juce::Base64::convertFromBase64(decoded, encoded))
        return {};
    return juce::JSON::parse(decoded.toUTF8());
}

void AIChatComponent::restoreBuiltSong(MessageData& data, const juce::var& saved) {
    if (data.planJson.isEmpty() || !saved.isObject())
        return;
    auto session = std::make_shared<SongSession>();
    if (!songsteps::parseSongPlan(saved.getProperty("plan", {}), session->reply.plan))
        return;
    session->phase = SongSession::Phase::built;
    session->detailsText = saved.getProperty("details", {}).toString();
    session->details = saved.getProperty("detailsRows", {});
    session->sentMelodyName = saved.getProperty("melodyName", {}).toString();
    session->sentMelodyClip = (juce::int64)saved.getProperty("melodyClip", 0);
    // A saved chat can be opened in another project, where that id names some other clip.
    session->melodyClipNeedsNameMatch = true;
    session->canApplyAgain = true;
    session->fadeInPending = false;
    data.song = session;
    // The plan's preview was taken against whatever project is open now; the card does not show it.
    data.planOk = true;
    data.planApplied = true;
}

void AIChatComponent::applySongAgain(size_t index) {
    if (index >= messages.size() || !messages[index].song || !messages[index].song->canApplyAgain)
        return;
    auto session = messages[index].song;
    session->noticeIsError = true;
    if (isWaitingForResponse) {
        session->notice = "Wait for the current answer to finish, then apply again.";
    } else {
        const auto result = aiService.applyProjectEdit(juce::JSON::parse(messages[index].planJson));
        juce::Logger::writeToLog("Song apply again: " + (result.ok ? juce::String("applied") : result.message));
        recordApplied(messages[index], result);
        session->noticeIsError = !result.ok;
        // The usual refusal is the song still being there (the engine will not make a second track of one name); its
        // own wording is for the model, so the card says what to do instead.
        if (result.ok)
            session->notice = "Added to the project again. One Undo takes it back.";
        else if (result.message.contains("already has a track with that name"))
            session->notice = "This song's tracks are still in the project. Undo it or delete them, then apply again.";
        else
            session->notice = "Could not apply this song: " + result.message;
    }
    refreshSongBubble(index);
}

} // namespace synth
