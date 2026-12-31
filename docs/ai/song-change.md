# Changing a song while it builds

The rules of the two streams are in [song steps](song-steps.md#steering-a-build); this is what the chat does with them.
`AIChatComponent::Steer` (`AIChatComponentSteer.cpp` for the streams, `AIChatComponentSteerOffer.cpp` for the offer) owns
every song stream, the plain build's too. What it knows about one song lives in `SongSession::steering` (`SongSteering.h`),
is session-only and is never saved: a reopened chat shows the song that landed and no offer.

## The field

Its placeholder is "Change something while it builds" while a message can change the song (`takesMessage`).
Enter sends the message to the song, not to the chat's routing; pins and quotes do not go with it. A second message
replaces an offer nobody pressed. The caret stays in the field when the offer lands, and Up from the field steps to the buttons.

## The offer

`SongChangeOffer` (id `songChangeOffer`) is a box under the Steps row. It draws a `SongChangeOfferView`: rows
and up to three buttons (`songChangeConfirm`, `songChangeKeepMine`, `songChangeKeepSong`). `Steer::viewOf` is the one place
that words it.

| State (`SongSteering::Offer`) | Shows | Buttons |
|---|---|---|
| `working` | "Working out what changes", dots | none |
| `offered` | You, Remove, Add, Redo, Keep; a Uses row when too few are left; "Working this out used 1 use." when it did | "Change it" with the price or Free (off with too few uses), Keep as is |
| `nothing` | "The song is already at 174 BPM." | OK |
| `refused` | why, in the warning colour | Try again and Keep as is, or OK when asking again cannot help |
| `making` | Now: the message | none |
| `askFirst` | what the user changed since the song went in, before any use is spent | Replace, keep mine / Replace all / Cancel |
| `askLanding` | the same, for a changed song that is ready | Replace, keep mine / Replace all / Keep as is |

A press carries the `serial` of the view it was made on, so a press on words that were just replaced does nothing.

## The song finished first

The offer stays on the finished card. A changed song is held (`SongArrival::hold`) until
`AIIntegrationService::replaceSong` takes the first one out and puts it in as one undo step. If the user changed something
the first song brought, the card asks before replacing, with the same three-way compare as the card's Undo. After Cmd+Z or
Shift+Cmd+Z the card describes whichever song is in the project (`followUndo`).

## Escape and leaving

Escape closes one thing at a time: an open offer; then a field with text, which gives up the keys and keeps its text;
then the build. It never closes the question about a changed song that is ready, because that song is paid for.

A new chat, another chat, a project opening and a replaced document close every stream and offer, and tell the server to
give each running build up (`Steer::leave`, [giving a build up](song-steps.md#giving-a-build-up)). Signing out closes the offer and the field; the build that runs is paid for and goes on. Cancel after the
first song landed stops the change only, and says how many uses it came to once the server answers.

## Tests

`AIChatComponentSteerTests.cpp`, `SongChangeOfferTests.cpp`, `SongChangeTests.cpp`, `SongStepsServiceTests.cpp`,
`AIChatComponentSongTests.cpp` (giving a build up).
