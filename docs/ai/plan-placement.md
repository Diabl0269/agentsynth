# Where a new part goes

The Place row on the edit plan card and the song plan card, and plans that apply by themselves.

## The Place row

When a plan's new part meets notes that are already there (a track of the same name or the same kind of part, over the
same bars), the card asks how it joins them: **Place**, a row of three segments between the change rows and the
buttons, with lines under it that name the tracks, one per effect. Each starts with a mark (`EffectMark.h`): + added,
~ changed, - removed. The shapes tell them apart without colour, and removed is a solid block.

| Segment | What Apply does | Lines |
|---|---|---|
| New track | adds a second track, numbered ("Drums 2") | + "A second track Drums 2 will be added" |
| Replace | clears the covered bars on that track, then writes the new notes | - "Clears bars 5-8 on Drums", + "Puts the new part there" |
| Merge into Drums ("Merge into yours" for several) | writes the new notes on top | ~ "New notes play together with yours on Drums, with your sound" |

A part with none of your tracks to go to adds its own line (+ "Bass becomes a new track"). A screen reader, the card's
tooltip and test mode get the lines as one sentence.

- Nothing in the way: no row. A name that is taken with nothing in its bars is numbered and asks nothing.
- The start comes from the request's words, then from the plan, else New track. A choice that cannot be made is off and
  its tooltip says why.
- The message keeps the model's own plan and the choice (`PlaceState`); the plan that runs is made from the two each
  time, against the project as it is ([timeline-ops.md](timeline-ops.md#where-a-new-part-goes)). Changing the choice
  reads the preview again, sends no request, and cross-fades the card's rows. Apply again goes the same way.
- The row is `PlaceRow`, shared with the song plan card; its segments are drawn by `SegmentLook.h`, as Length and Detail
  are. One Tab stop, Left and Right, value and line for a screen reader. In a narrow chat the name goes above and Merge
  takes a row of its own; a long track name is cut with "...", whole in the tooltip. It grows in over 160 ms, the
  highlight slides and the lines cross-fade, the height following their count; Reduce Motion fades only.
- After Apply only the lines stay, saying what was done ("Merged into Drums"): they move up as the segments fade, cut off
  above it so no words cross. The exported chat carries them too. The
  choice is saved in the chat as a `<!-- place:... -->` marker, taken out before the turns go to the model.
- An outside agent's request does not wait: it takes the starting choice.
- An edit made while the AI was working is checked against the plan in the choice shown
  ([edit-while-thinking.md](edit-while-thinking.md)). The choice stays open beside a Recalculate offer, and a
  recalculated answer keeps a choice the person picked.

Code: `AIChatComponentPlacement.{h,cpp}`. Tests: `PlaceRowTests.cpp`, `AIChatComponentPlacementTests.cpp`.

## Plans that apply by themselves

Preferences, AI, "Apply plans by themselves" (`applyPlansByThemselves`, off to begin with; also a Cmd+K switch). On, an
edit plan goes into the project as it arrives and its card offers Undo. It never does for a plan that asks where its
part goes, a plan that uses something changed while the AI was working (its Recalculate offer waits), a song (it waits for
Build), a refused plan, a chat opened from History, or an outside agent's request, which
applies its plan itself. Code: `Placing::applyByItself`.
