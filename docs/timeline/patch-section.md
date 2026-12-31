# The Patch section

The `TrackKind::Automation` track holds the lanes of modules no track plays
([which track a lane lands on](automation.md#which-track-a-lane-lands-on)). `TimelineDoc` keeps it **after every other track** on
every path: `addTrack` appends other tracks above it, `moveTrack` never moves it nor places a track
below it, and `fromVar` re-orders an older file. Its header row is a 26 px **section header**
(a per-track row-height override in the layout) spanning the header column and the lanes region in
surface-hi: fold arrow, "Patch" and a count ("2 voices, 8 lanes"), with no swatch, M/S/R, chips or
clip row. Its lanes are ordinary lane rows with the curve in text-muted. The reorder drag treats
it as no slot. When a Move or Delete takes its last lane, `TimelineDoc::removeEmptyAutomationTracks()`
removes it inside the same undo step; opening a project already drops an emptied one.

Under it the lanes sit under **headings** (`PatchHeadingRow`, 24 px), one per home, in this order:

| Heading | Heads the lanes of | Named after |
| --- | --- | --- |
| a voice | what one note source no track plays reaches on its own, plus its modulators | the group holding the source, else the source's card |
| Shared | modules two voices, or two tracks with no group, use | "Shared" |
| Master, then each bus | the master, the output and bus strips | "Master", or the strip's name |

A heading shows its fold arrow, name, module count and lane count. Its tooltip lists the module chain
(for Shared, who uses them). Headings start open, cannot be dragged, and follow a rename. A voice with
no lanes has no heading. The rows are keyboard stops like the section header and track folds: Up/Down
move, Return folds (Space stays the transport's), Rename (F2 or Option+R) renames the module or group the heading is
named after, and the accessible name is "<name>, N lanes".

A lane whose module was deleted is kept, above the headings, reading "Missing module".

Headings are derived, never saved: `LaneHomeModel::patchSections()` groups the Automation track's
lanes each time the timeline or the graph changes, so the project format has one Automation track.

A lane under a **track** whose module other tracks use too carries a small two-ring mark after its
name, with the tooltip and screen-reader description "Shared with <track names>".

A lane whose home changes (a group edit, a cable, a rename that re-sorts the headings, or their undo)
glides from where it stood to its new place; a new heading opens like a track fold
([lane motion](lane-motion.md#lanes-that-change-home)). A project load places
everything at once. A fold the user closed stays closed: a lane that moves under a folded track is
counted in its header, as with Move to track.
