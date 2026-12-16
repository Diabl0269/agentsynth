#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace synth::songsteps {

struct PlanSection; // SongSteps.h; callers that read its fields include it

/** One built track of a song, as the details show it: its name (drawn in the track's colour) and the muted rest. */
struct SongDetailsTrack {
    juce::String name;
    juce::String rest; // "<modules>, <N> notes"
    bool playsMelody = false;
};

/** What a built song's details show, as data: the request, the melody the song was built around (if any), a row per
 *  built track, and the plain lines (sections, automation, "and N more"). The card draws rows from it; plainText() is
 *  the same content as text, for copying and for a screen reader. Pure: read from the envelope the build returned and
 *  the plan's sections, so it is the same on a rebuilt card and testable without a UI. */
struct SongDetails {
    juce::String request;     // the words the song was asked with, cut at kMaxPromptChars
    juce::String melodyName;  // the melody the request carried; empty when none
    juce::String melodyTrack; // the track that plays it; empty when the song was not built around a melody
    std::vector<SongDetailsTrack> tracks;
    juce::StringArray notes; // after the tracks: "... and N more tracks", the sections, one line per automation lane

    bool builtAroundMelody() const { return melodyTrack.isNotEmpty(); }
    bool isEmpty() const { return request.isEmpty() && !builtAroundMelody() && tracks.empty() && notes.isEmpty(); }

    /** The melody row's words: "Your melody "<name>" plays on <track>", or, when the melody's clip is no longer in the
     *  project, that it is not in this project. Empty when the song was not built around a melody. */
    juce::String melodyLine(bool clipInProject) const;
    /** Every line of the details, in the order the card shows them. */
    juce::String plainText(bool clipInProject) const;

    juce::var toVar() const;
    static SongDetails fromVar(const juce::var& saved);
    /** Details made of plain lines only, for a saved song that predates the structured form. */
    static SongDetails fromPlainText(const juce::String& text);
};

/** The details of a built song. Lines are cut at kMaxDetailLines tracks or lanes with a count of how many were left
 *  out. `melodyTrack` is the plan's lead track when the server built around a given melody, else empty. */
SongDetails buildSongDetails(const juce::String& prompt, const juce::String& melodyName,
                             const juce::String& melodyTrack, const juce::var& envelope,
                             const std::vector<PlanSection>& sections);

// The text under a built song's "Show details": one line per track (its sound modules and how many notes it plays),
// one line for the sections with their bars, and one line per automation lane. Empty when the envelope holds none of
// it.
juce::String buildSongDetailsText(const juce::var& envelope, const std::vector<PlanSection>& sections);

/** The opening lines of a built song's details: "Your request: <prompt>" (cut at kMaxPromptChars) and, when the server
 *  built around a given melody (`melodyTrack` not empty), the melody line; `clipInProject` says whether the melody's
 *  clip is still in the open project. Empty prompt and no melody give an empty string. */
juce::String songOriginText(const juce::String& prompt, const juce::String& melodyName, const juce::String& melodyTrack,
                            bool clipInProject);

inline constexpr int kMaxPromptChars = 400;
inline constexpr int kMaxDetailLines = 40;

} // namespace synth::songsteps
