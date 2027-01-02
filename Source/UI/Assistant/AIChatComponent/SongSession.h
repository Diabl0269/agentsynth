#pragma once

#include "AI/AIProvider.h"
#include "AI/SongSteps/SongSteps.h"
#include <juce_core/juce_core.h>

namespace synth {

/** Which section is open: by name, and which one of that name, since a plan may repeat a name. Empty name: none. */
struct SongSectionRef {
    juce::String name;
    int nth = 0;
};

struct PlaceState;   // PlaceState.h
struct SongSteering; // SongSteering.h

// Everything the two song cards show, kept in the chat message (MessageData::song) and never in a card: the chat
// rebuilds its bubbles on a redraw, so a card is only a view of this.
struct SongSession {
    enum class Phase { ready, replanning, building, built, failed, dismissed };

    juce::String requestText;
    songsteps::PlanReply reply;
    juce::String sentMelodyName;     // the melody the first plan request carried; kept through re-plans
    std::int64_t sentMelodyClip = 0; // the timeline clip id of that melody (0 when unknown); kept through re-plans
    // The session came back from a saved chat, so the clip id may belong to another project: the clip only counts when
    // it still has the melody's name.
    bool melodyClipNeedsNameMatch = false;
    int lengthIndex = 1; // 0 short (2 min), 1 medium (3 min), 2 long (4+)
    int detailIndex = 1; // 0 light, 1 full, 2 rich
    Phase phase = Phase::ready;

    juce::String notice;           // one line under the buttons: the plan timed out, a re-plan failed
    bool noticeIsError = false;    // the notice is a failure: it goes when the account signs in or out
    bool needsSignIn = false;      // the account is signed out on a hosted provider: the card asks to sign in
    bool waitingForSignIn = false; // Build was pressed while signed out: a sign-in builds this card
    songsteps::BuildModel model;
    bool listOpen = false;
    std::shared_ptr<PlaceState> place; // where the song goes when music is in the way (AIChatComponentPlacement.h)
    SongSectionRef openSection;        // the section whose details are open on the card
    // The built song described in plain words (SongDetailsText), kept once the build is done; "Show details" reads it.
    juce::String detailsText;
    // The same details as data, which the card draws as rows (SongDetails in SongDetailsText.h); detailsText is its
    // plain text.
    juce::var details; // songsteps::SongDetails::toVar()
    bool detailsOpen = false;
    // The thumbs on the built song: 0 none, 1 up, 2 down (AIChatComponent::PatchRatingUiState), and the comment.
    int rating = 0;
    juce::String ratingComment;
    bool cancelled = false;
    // The built song's edit plan is kept with the message, so the card offers "Apply again".
    bool canApplyAgain = false;
    // The live project around the build is kept for this session, so the card offers Undo while the song is in the
    // project and Apply again once it is taken out (the rest of the time, only Apply again).
    bool undoable = false;
    bool undone = false;
    juce::String failureText;
    int usesToSay = 0;                      // refunded: how many uses the card names; 0 = the plan's price
    juce::String stoppedLine;               // cancelled: the card's line about what it cost
    std::shared_ptr<SongSteering> steering; // its builds and the change asked for, once Build was pressed
    // The result of a song the project refused: it was charged, so it is kept to be applied again with no request.
    std::shared_ptr<const songsteps::StreamEvent> rejectedResult;
    bool holdActions = false; // set while a just-ended card is drawn, so its end buttons fade in afterwards
    juce::uint32 buildStartMs = 0;
    juce::uint32 buildEndMs = 0;
    int turnIndex = -1;              // the ChatTranscript turn this session's plan and build are recorded in
    bool fadeInPending = true;       // the card that takes this phase fades in once
    bool buildAfterDownload = false; // Download first was pressed: build as soon as the core instruments are installed

    static const char* lengthName(int index) {
        static const char* names[] = {"short", "medium", "long"};
        return names[juce::jlimit(0, 2, index)];
    }
    static const char* detailName(int index) {
        static const char* names[] = {"light", "full", "rich"};
        return names[juce::jlimit(0, 2, index)];
    }

    /** The segment a plan falls under, so the card opens showing what the plan really is. */
    static int lengthIndexFor(const songsteps::SongPlan& plan) {
        const double seconds = plan.seconds();
        return seconds <= 150.0 ? 0 : (seconds <= 210.0 ? 1 : 2);
    }
    static int detailIndexFor(const songsteps::SongPlan& plan) {
        if (plan.tracks.size() >= 6 || plan.laneCount >= 10)
            return 2;
        return (plan.tracks.size() <= 4 && plan.laneCount <= 4) ? 0 : 1;
    }

    juce::uint32 elapsedMs(juce::uint32 nowMs) const { return (buildEndMs != 0 ? buildEndMs : nowMs) - buildStartMs; }
    /** Takes a new plan; the choices follow the plan only the first time, so a re-plan keeps what the user picked. */
    void adoptPlan(const songsteps::PlanReply& newReply, bool followPlan) {
        if (&newReply != &reply) // juce::var frees its object when assigned to itself
            reply = newReply;
        if (followPlan) {
            lengthIndex = lengthIndexFor(reply.plan);
            detailIndex = detailIndexFor(reply.plan);
        }
    }
};

/** "0:34" for a duration in milliseconds. */
inline juce::String formatClock(juce::uint32 ms) {
    const int seconds = (int)(ms / 1000);
    return juce::String(seconds / 60) + ":" + juce::String(seconds % 60).paddedLeft('0', 2);
}

} // namespace synth
