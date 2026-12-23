#pragma once

// What the Sounds view shows and says for a sound, a folder or a place. Pure, so the wording is unit-testable
// without a component or a native accessibility peer.

#include "SoundBrowser/LoopStretch.h"
#include "SoundBrowser/SoundEntry.h"
#include "UI/Library/SoundBrowser/SoundBrowserPackLayout.h"
#include "UI/Library/SoundBrowser/SoundDetailFields.h"

namespace synth::shapes {
struct LibraryShape;
}

namespace synth::ui {

/** What a name is shown as: a name with no upper-case letter that starts with a lower-case one gets a capital first
 *  letter ("crow" -> "Crow", "kick-01" -> "Kick-01"); "iPhone", "808 kick" and "Wolf" stay. Display only: search, sort,
 *  keys, paths and the rename editor use the file's own name. */
juce::String displayName(const juce::String& name);

/** "0.8 s", "12 s", "1:05". */
juce::String formatSoundLength(double seconds);

/** Whole bars of 4/4 a loop of `seconds` lasts at `tempo`; 0 when either is unknown. */
int soundBarCount(double tempo, double seconds);

/** One detail of a sound as each surface words it: the row ("Am"), the screen reader ("A minor") and the footer
 *  ("Key Am \u00b7 song Dm"). */
struct SoundDetailPart {
    enum class Field { Bpm, Bars, Length, Key };
    Field field;
    juce::String row;
    juce::String spoken;
    juce::String footer;
};

/** The details a sound has among those switched on, always in the order BPM, bars, length, key: the one list the row,
 *  the spoken description and the footer are all made from. BPM, bars and key are a loop's only (no bars when the
 *  length rounds to 0 bars); an .sfz instrument has none. */
std::vector<SoundDetailPart> soundDetailParts(const synth::soundbrowser::SoundEntry& entry,
                                              const SoundDetailFields& fields = {}, const juce::String& songKey = {});

/** The right-hand column of a row: "0.8 s" for a one-shot, "120 BPM . 2 bars . 4.0 s . Am" for a loop (the dot is
 *  U+00B7), "instrument" for an .sfz. `maxParts` keeps only that many, for a narrow row: the length is dropped first,
 *  then the bars, then the BPM, and the key last. */
juce::String soundDetailText(const synth::soundbrowser::SoundEntry& entry, const SoundDetailFields& fields = {},
                             int maxParts = 4);

/** The same fields as the row, as the footer lists them; empty when there are none. */
juce::String soundFooterFieldsText(const synth::soundbrowser::SoundEntry& entry, const SoundDetailFields& fields,
                                   const juce::String& songKey);

/** What the footer says about a loop's key: "Key Am . song Dm" (the dot is U+00B7), "Key Am" while the song has no
 *  key, "Key Am (detected)" when the key was found from the audio; empty for a sound that is not a loop or whose key
 *  is unknown. */
juce::String soundKeyMetaText(const synth::soundbrowser::SoundEntry& entry, const juce::String& songKey);

/** The most a row `rowWidth` wide gives a sound's detail: 60% of the space between the margins, so the name keeps room
 *  at the narrowest sidebar. */
float soundDetailMaxWidth(int rowWidth);

/** soundDetailText with the fewest parts dropped (length, bars, BPM, key last) that make it at most `maxWidth` wide
 *  in `font`; the last part alone when even that is wider. */
juce::String soundDetailTextFitting(const synth::soundbrowser::SoundEntry& entry, const juce::Font& font,
                                    float maxWidth, const SoundDetailFields& fields = {});

/** What the footer says under a loop about Match key: "Plays 2 semitones up, to D minor", "Already in D minor", "No key
 *  in the song", "This loop has no key"; empty when Match key is off. */
juce::String matchKeyText(const synth::soundbrowser::LoopTarget& target);
// Why Match key does nothing for a sound that is not a loop (empty for a loop); shown while the switch is on.
juce::String matchKeyNotLoopText(synth::soundbrowser::SoundKind kind);
// The same reason cut short to fit the footer's second line, where the long text would be ellipsised.
juce::String matchKeyNotLoopFooterText(synth::soundbrowser::SoundKind kind);

/** "acoustic-snare-center, one-shot, 0.8 seconds, 2 of 23"; a loop reads "dusty, loop, 120 BPM, 2 bars, 4.0 seconds,
 *  A minor, 3 of 9" (the same fields as the row, in words, in the same order). */
juce::String describeSoundForAccessibility(const synth::soundbrowser::SoundEntry& entry, int position, int count,
                                           const SoundDetailFields& fields = {});
/** "Drums, folder, 24 sounds, 2 of 5". */
juce::String describeFolderForAccessibility(const juce::String& name, int soundCount, int position, int count);
/** "Core instruments, 214 sounds, 3 of 6"; a non-empty `status` ("Scanning", "Not found") replaces the count. */
juce::String describePlaceForAccessibility(const juce::String& name, int soundCount, int position, int count,
                                           const juce::String& status = {});
/** "Animals, not downloaded, 12 MB, press Return to download, 4 of 7" (or "downloading", with no button hint). */
juce::String describePackOfferForAccessibility(const juce::String& name, const juce::String& size, bool busy,
                                               int position, int count);
/** "Get more, 2 packs, expanded, 5 of 8" (or "collapsed"). */
juce::String describePackHeadingForAccessibility(int packs, bool open, int position, int count);
/** "Add folder, press Return to choose a folder, 7 of 8". */
juce::String describeAddFolderForAccessibility(int position, int count);
/** "ah, filter shape, built in, 3 of 20"; `kindWord` is "filter" or "lfo". Saved shapes read "saved by you". */
juce::String describeShapeForAccessibility(const juce::String& name, const juce::String& kindWord, bool factory,
                                           int position, int count);
/** "Filter shape, yours" or "LFO shape, factory": what the footer says under a shape's name. */
juce::String shapeKindAndSource(const synth::shapes::LibraryShape& shape);
/** What this platform calls its file browser: "Finder", "File Explorer", or "the file manager" on Linux. */
juce::String fileManagerName();
/** "Path, Places, Core instruments, Drums". */
juce::String describePathForAccessibility(const juce::StringArray& parts);

} // namespace synth::ui
