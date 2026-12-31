#pragma once

#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/SongSteps/SongBuildChain.h"
#include "AI/SongSteps/SongChange.h"
#include "SongChangeOffer.h"
#include <optional>
#include <vector>

namespace synth {

/** What the builds the app gave up cost, as far as the server has said. */
struct SongStopCost {
    bool waiting = false; // a reply is still to come
    bool upTo = false;    // some charge is not known, so `uses` is a ceiling
    int uses = 0;
    /** `subject` is who spent: "This build", "It". */
    juce::String sentence(const juce::String& subject) const {
        if (waiting)
            return "Stopping the build...";
        return subject + (upTo ? " may have used up to " : " used ") + juce::String(uses) +
               (uses == 1 ? " use." : " uses.");
    }
};

/** Changing a song while it builds (docs/ai/song-steps.md#steering-a-build): its builds, the songs they brought and
 *  the change being talked about. Kept in the SongSession; AIChatComponentSteer.cpp moves it, the card reads `view`. */
struct SongSteering {
    /** One stream, at the number the chain gave it. */
    struct Build {
        AIProvider::RequestId request;
        songsteps::PlanReply reply;                  // the plan it builds, and its price
        juce::String words;                          // everything asked for so far, for the chat history
        std::optional<songsteps::SongChange> change; // none for the first build
        juce::String asked;                          // the message that change answers
        bool paid = true;                            // false once the server refused it or gave the uses back
        bool refunded = false;
        // Set once the server is told to give this build up: what it answered about the cost.
        enum class Charge { notAsked, waiting, known, unknown };
        Charge charge = Charge::notAsked;
        int charged = 0; // Charge::known
    };
    /** A song that went into the project, whole, so the card can go back to it when Cmd+Z does. */
    struct Song {
        int build = 0;
        songsteps::StreamEvent done;
        ProjectEditResult edit;
    };
    /** A paid song that waits for the answer to "you moved something since". */
    struct Held {
        int build = 0;
        songsteps::StreamEvent done;
    };
    int rejected = 0; // the build whose song the project refused (SongSession::rejectedResult)

    enum class Offer {
        none,
        working,    // the server works out what changes
        offered,    // what changes and the price
        nothing,    // the change changes nothing
        refused,    // it cannot be worked out, started or made: `problem`
        askFirst,   // the song in the project was edited: asked before anything is spent
        askLanding, // the same, with the changed song already here (`held`)
        making      // "Now": the change is being built
    };

    std::vector<int> stopped; // the builds whose cost the last Cancel names
    juce::String stopNotice;  // the change notice that Cancel wrote, rewritten when the cost arrives
    int droppedBuild = -1;    // the change whose stream dropped, and the offer state that says so
    int droppedSerial = -1;

    songsteps::SongBuildChain chain;
    std::vector<Build> builds; // one per number of the chain
    std::vector<Song> songs;   // oldest first
    size_t songShown = 0;      // the one the project holds and the card describes
    std::optional<Held> held;
    bool over = false; // stopped by the user or by leaving: whatever still arrives is ignored

    Offer offer = Offer::none;
    int serial = 0; // counts the states, so a late answer or press is recognised
    AIProvider::RequestId asking;
    juce::String asked;
    songsteps::SongChange change;
    juce::String problem;    // refused, or an offer the server would not start yet
    juce::StringArray moved; // the settings the user moved since the song went in
    bool canAskAgain = false, outOfUses = false;
    int leftWhenRefused = -1; // the count shown when the server said there were too few: it was wrong
    bool keepMine = true;     // the answer to askFirst, used again when the song lands
    juce::StringArray agreed; // the moved settings it was about
    SongChangeOfferView view;

    /** The words of the newest build that was not refused and did not fail: what a change adds its own to. */
    const juce::String& wordsSoFar() const {
        using State = songsteps::SongBuildChain::State;
        size_t base = 0;
        for (size_t n = 1; n < builds.size(); ++n)
            if (const auto state = chain.build((int)n).state; state != State::failed && state != State::dropped)
                base = n;
        return builds[base].words;
    }
    /** What build `n` costs: the server's number for one given up, else its price. */
    int usesOf(size_t n) const {
        const auto& build = builds[n];
        return build.charge == Build::Charge::known ? build.charged : build.reply.units;
    }
    /** The cost of the given-up builds `numbers`, one that is not known counted at its price. */
    SongStopCost stopCost(const std::vector<int>& numbers) const {
        SongStopCost cost;
        for (const int n : numbers) {
            const auto& build = builds[(size_t)n];
            cost.waiting = cost.waiting || build.charge == Build::Charge::waiting;
            cost.upTo = cost.upTo || build.charge == Build::Charge::unknown;
            cost.uses += usesOf((size_t)n);
        }
        return cost;
    }
    /** The change notice after a Cancel: empty of uses when a free change had none to take. */
    juce::String stoppedChangeNotice() const {
        juce::String text("The change was stopped.");
        int price = 0;
        for (const int n : stopped)
            price += builds[(size_t)n].reply.units;
        const auto cost = stopCost(stopped);
        if (price > 0 && (cost.waiting || cost.uses > 0))
            text << " " << cost.sentence("It");
        return text;
    }
    /** Uses spent on the builds that were not refused or refunded. */
    int usesSpent() const {
        int uses = 0;
        for (size_t n = 0; n < builds.size(); ++n)
            uses += builds[n].paid ? usesOf(n) : 0;
        return uses;
    }
    int usesReturned() const {
        int uses = 0;
        for (const auto& build : builds)
            uses += build.refunded ? build.reply.units : 0;
        return uses;
    }
    juce::String labelOf(const songsteps::StepInfo& step) const {
        const int n = chain.shown();
        return n > 0 && builds[(size_t)n].change ? songsteps::changeStepLabel(step, *builds[(size_t)n].change)
                                                 : step.label;
    }
};

} // namespace synth
