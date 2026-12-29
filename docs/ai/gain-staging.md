# Gain staging of AI-built channels

A model sets module levels by feel, so some channels of an AI-made song peaked far over full scale (a Drum Kit at
+5 dBFS, a pad at +13) while others sat 20 dB lower, and the mixer meters showed red. Every fader started at 0 dB and
every VCA at 1.0, so the cause is the modules' own levels and how their voices add up, not a fader the model moved.

## The pass

After a batch that **added channel strips** (an edit plan or song build applied through `MainComponentTimelineOpsHost::recordBatch`):

1. `gainstaging::planWindows` picks where to measure. An arrangement of up to 640 beats (beat 0 to the last note's end,
   melodic tracks only) is rendered whole, in one window, so every peak of the song is heard. A longer one falls back
   to the busiest stretches: for each melodic track its four busiest 4-beat stretches (a note counts its velocity
   times the beats it sounds in the stretch), started up to 8 beats early so held notes are heard, merged where they
   touch and capped at 640 beats in all (the busiest stretch of every track is always kept). No notes, no render.
2. `gainstaging::ChannelStagingRun` renders those windows with the Export Stems path (`StemSession`, 32-bit float, so
   overs are measured) and keeps each channel's loudest sample. It renders a **copy** of the engine (graph, clips, tempo
   and pan law taken at apply time), a few blocks per timer tick on the message thread (`kSliceMs`), so the window keeps
   reacting, playback and the transport are not touched, and a knob moved meanwhile stays moved. The status bar shows
   "Balancing channel levels..." with a percentage.
3. `gainstaging::planTrims` lowers the fader of each **new** channel whose peak is over -3 dBFS until the peak sits
   0.5 dB under it (`kTrimMarginDb`: two renders of the same song differ by a few tenths of a dB, so aiming at exactly
   -3 could still read over on the next one), rounded down to the fader's 0.1 dB step. The fader is linear, so one measurement is enough. Nothing is ever raised, and
   channels that already existed are not touched.
4. The fader moves belong to the batch's own undo step (`ChannelStagingController` appends an action to it at apply
   time and fills it when the measurement lands), so one Cmd+Z removes the build and redo brings it back with its
   faders. A build undone before the measurement lands comes back trimmed on redo. A fader the user moved meanwhile is
   left alone. Steps recorded meanwhile snapshotted the untrimmed faders, so undoing or redoing one of them puts the
   trim back. The chat card's snapshot of the build is corrected too, so its Undo does not see the trim as a hand edit.
   A new or loaded project drops the step, and the result with it.

A caller with no message loop (the eval harness, tests) finishes the run with `MainComponentTimelineOpsHost::finishGainStaging`.

Only the faders move; module levels, VCA gains, sends and the Master are the model's and the user's. Measuring never changes the
project: it happens on the copy. A song
too long to render whole is measured on its busiest stretches only, so a part that is loudest somewhere else can
still pass the target a little.
