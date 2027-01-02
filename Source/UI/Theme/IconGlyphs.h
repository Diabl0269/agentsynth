#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::theme {

// Record red, and deliberately theme-independent: a hardware record LED is red on every desk, and an engaged record
// button drawn in a theme's accent stops reading as "armed". Shared by the timeline and the status bar.
inline constexpr juce::uint32 kRecordRedArgb = 0xFFE53935;
// What a screen reader adds to either Record button while it is engaged and nothing is recorded yet.
inline constexpr const char* kRecordWaitingDescription = "Waiting to record. Press to cancel";

// The glyphs drawn as plain paths instead of IconLibrary SVGs, so they render the same in the
// headless test build (where the embedded SVGs are null). They are the glyph set of
// synth::ui::IconButton; IconLibrary stays the home of every other icon.
enum class Glyph {
    Play,
    Stop,
    RecordIdle,
    RecordOn,
    Loop,
    Punch, // the punch range: two brackets round a record dot
    ReturnToStart,
    Metronome,
    Close,
    Pin,
    PinOn,
    Delete,
    MenuDots,
    EyeOpen,
    EyeHidden,
    SidePane,     // a window with a divider after its left strip: a side pane that is closed
    SidePaneOpen, // the same window with the left strip filled: a side pane that is open
    // One period of an oscillator's waveform, for a modulator row's shape icon.
    ShapeSine,
    ShapeTriangle,
    ShapeSaw,
    ShapeSquare,
    ShapeRandom, // sample and hold: a staircase of uneven steps
    ShapeCustom, // a drawn wave: a curve with its points marked
    // The markers before a timeline lane header's name, drawn on a 14 px grid at any size.
    LaneAutomation, // a rising and falling line with two points on it: changes drawn over time
    LaneMod,        // one wave: a modulator moves the parameter
    Swap,           // two opposite arrows: two views trade places
    Detach,         // a window with an arrow leaving its corner: a view opens in its own window
    Link,           // two linked chain rings: two things joined into one (a stereo pair)
    Speaker,        // a loudspeaker with two sound waves: hear it
    Mute,           // the same loudspeaker with a cross: the sound is off (the status bar's master mute)
    // The AI panel's line icons, drawn on a 16 px grid at 14 px in the style of Swap.
    Plus,      // a plus: add or start a new one (a new chat)
    Clock,     // a clock face: what came before (the chat history)
    Export,    // an arrow leaving a tray: save a copy out of the app (not Detach, which opens a window)
    Send,      // a paper plane: send the message
    Person,    // a head over shoulders: the account, signed in or out
    Retry,     // a circle arrow: send the same request again
    Note,      // two beamed eighth notes: a melody (the song plan card's melody line)
    Knowledge, // an open book: the notes the assistant reads (the AI panel's Knowledge)
    // The brand marks of the welcome screen's social links, the same drawings as the website's.
    SocialDiscord,   // a chat bubble with two eyes
    SocialYouTube,   // a rounded screen with a play triangle
    SocialGitHub,    // the Octicons mark
    SocialTikTok,    // a note with a flag
    SocialInstagram, // a rounded square, a lens and a dot
    Cable,           // a short cable with a plug at each end: audio patched straight through (the mixer's Direct)
    Reply,           // an arrow that turns back on itself: reply to the card it sits on (the AI panel)
    ReplyAdd,        // a speech bubble with a plus: add this reply to the message (the AI panel)
    Edit,            // a pencil, tip down-left: edit this message (the AI panel)
    Sync,            // a note between two beat lines: the speed follows the song tempo
    DashedLine,      // a dashed wave: show what plays behind the edited curve (the morph map cards)
    ViewDrumGrid,    // two rows of three pads: the drum machine view
    ViewNotes        // note bars at different heights: the piano roll view
};

// Fills or strokes `glyph` in `colour`, centred in the shorter side of `area`. Nothing else is drawn.
void paintGlyph(juce::Graphics& g, Glyph glyph, juce::Rectangle<float> area, juce::Colour colour);

} // namespace synth::theme
