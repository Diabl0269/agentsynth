#pragma once

class MainComponent;

// Recording by playing (docs/timeline/punch.md#recording-by-playing): while punch is on and a track is armed, Play
// records the punch range on its own, once per Play or locate, and the transport rolls on. Message thread only.
struct MainComponentPunchRecord {
    struct State;
    struct Steps;
    /** The user started the transport: call right after the play() it posted. */
    static void playPressed(MainComponent& owner);
    /** Once per 10 Hz tick, before anything there commits a take. */
    static void tick(MainComponent& owner);
    /** Every Record press or release, before it is handled; true when it ended a punch recording and nothing is left
     *  to do. Recording by hand keeps this roll's punch off. */
    static bool recordPressed(MainComponent& owner, bool wantRecording);
    /** Ends the recording now, waiting or running: what was played inside the range becomes the take. */
    static void end(MainComponent& owner);
    /** True from Play until the playhead reaches the range. */
    static bool isWaiting(const MainComponent& owner);
    /** Where the growing strips are drawn to, for a playhead at `beat`: only ever inside the range. */
    static double stripBeat(const MainComponent& owner, double beat);
};
