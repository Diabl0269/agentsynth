# Mixer channel link

Link several mixer strips so their faders, mute and solo move together. The link is a view setting kept in the
project, not part of the audio graph: the engine knows nothing of it.

## The model

`MixerViewDoc` holds the link groups (`getLinkGroup`, `linkChannels`, `unlinkChannel`) as lists of strip uuids and saves
them as `"links"` beside the other mixer view settings. A group has at least two members, a strip is in at most one
group, and Master and Direct cannot be linked. Deleting a strip drops it from its group (`retainOnly`); a group left with
one member dissolves. A project file with a malformed `"links"` entry loads with no links at all.

## What follows

- **Fader.** At the start of a drag each other member's level is noted. While the drag runs every member moves by the
  same dB, each clamped at its own ends, so a member held at its top stays there and comes back to its noted level when
  the drag returns. The keyboard nudge moves every member by the nudge step the same way, even when the focused strip
  is already at its end. The whole gesture is one undo step (`MixerFader::followPeers`; peers are moved while
  `followDepth_` is above zero, which stops their own faders opening an undo step).
- **Mute and solo.** Pressing M or S on a linked strip sets every member to the new state of the pressed one (not a
  toggle of each), in the same undo step. Solo goes through `AudioEngine::setChannelStripSoloed`.
- **Hidden strips** follow too: peers are resolved by uuid from the graph (`NodeUuidCache`), never from built columns.
- **Not linked:** automation, presets and MIDI changes that happen outside a fader gesture move only their own strip,
  and the timeline track header's M and S buttons act on their own track.

## Making and breaking a link

- Select two or more strips (Shift or Cmd click, or Shift+arrows), then press **G** (`mixerToggleChannelLink`, rebindable,
  command palette "Link or Unlink Mixer Channels") or choose **Link Selected Channels** in the strip's menu.
- With fewer than two strips selected G shows a short hint instead of doing nothing.
- On a linked strip G, the menu's **Unlink Channel** or the strip's link chip unlinks that strip, and leaves only it
  selected ([dropping a selection](strip-focus.md#select-delete-and-move-strips)).
- Linking and unlinking are one undo step each (the label is "Change mixer view").

## The link chip

A lit link chip sits among the header badges of every linked strip, fading in and out with the other badges
(`MixerColumnHeader::setLinkedWith`). Its tooltip and screen-reader name list the other members and the key; it is a
Tab stop and Return or Space unlinks. With Reduce Motion it appears without the fade.

## Test mode

`Tools/ui-verify/scenarios/mixer-channel-link.yaml` links three
strips, drags a fader with a glide and presses M.
