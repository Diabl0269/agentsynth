#pragma once

// ShapeListAdapter.h -- what the shape list editor and the morph map need from whatever owns the shapes: read and
// write the list, bracket one undoable edit, and describe the axes. The Filter's Custom shapes are the first
// implementation (FilterShapesAdapter); another shape list (the LFO's custom wave) plugs in the same way.
#include "Modules/Lfo/LfoCustomWave.h"
#include "Modules/Shapes/MorphPerNote.h"
#include "Modules/Shapes/MorphShapes.h"
#include <array>
#include <functional>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

namespace synth {
struct MusicalScale;
struct MorphNoteDot; // Modules/Shapes/MorphNoteDots.h
} // namespace synth

namespace synth::ui {

namespace curvegrid {
struct CurveGrid;
struct AxisGuides;
} // namespace curvegrid

/** One shape: a name, a curve in LfoCustomWave's point model (x across, y in 0..1) and a position on the morph map. */
struct ShapeItem {
    juce::String name;
    LfoCustomWave curve;
    std::vector<float> position; // map x, map y
    /** The ARGB the user gave this shape's dot and chip; empty wears the palette colour its index gives. */
    std::optional<juce::uint32> colour;
    /** The palette slot its dot and chip wear without a picked colour; kept when other shapes come and go. -1 wears
     *  the slot of its list index. */
    int colourIndex = -1;
    /** The adapter's own name for what this item stands for, carried through every edit untouched; 0 for none. */
    int payload = 0;

    bool operator==(const ShapeItem& other) const {
        return name == other.name && curve == other.curve && position == other.position && colour == other.colour &&
               colourIndex == other.colourIndex && payload == other.payload;
    }
};

/** A curve the shape window's Pick shape menu can stamp onto a shape. */
struct ShapeStartFrom {
    juce::String name;
    LfoCustomWave curve;
};

/** The band and repeat count a periodic draw shape stamps with. */
struct ShapeDrawRange {
    float lo = 0.5f; // curve y of the shape's low points
    float hi = 0.9f;
    int cycles = 3;
};

/** Where the module's Pitch input stands, which By hand and By pitch need to tell notes apart. */
enum class PitchInput {
    Connected,      ///< A cable feeds it (or the adapter needs none).
    Missing,        ///< No cable, but one can be made from the voice chain's Pitch source.
    MissingNoSource ///< No cable and nothing upstream carries pitch.
};

/** What an adapter cannot do itself (it knows no GraphEditor): the card supplies them (notePitchHooks). */
struct PitchHooks {
    /** The module's Pitch input state. Unset: Connected. */
    std::function<PitchInput()> state;
    /** Cables the voice chain's Pitch source to the module's Pitch input; called inside the undo step. */
    std::function<void()> connect;
    /** The voices whose keys are down (bit n for voice n); nullopt when the module hears its notes end by itself, or
     *  nothing can tell. A pitch, and often the sound into a module, stays up after its note. */
    std::function<std::optional<unsigned>()> held;
};

/** The grid control a shape list offers above its curve. `names` are the choices, the first being Off. */
struct ShapeGridOffer {
    /** The shared note-length box, a short row of segments for a small choice, or the frequency rows (kind, steps,
     *  level, key, root: PitchGridRows), which build their own grid and leave `names` and `gridFor` unused. */
    enum class Control { noteLengthBox, segments, pitchRows };
    Control control = Control::noteLengthBox;
    juce::StringArray names;
    juce::String title;
    juce::String tooltip;
    /** The curve editor's grid for a choice; nullopt means free (no grid, no snapping). */
    std::function<std::optional<curvegrid::CurveGrid>(const juce::String& name)> gridFor;
};

/** The morph cursor on every direction the sound reads it on: the depth is empty while 3D is off, and `extra` names
 *  the Morph 4..6 that are switched on. */
struct ShapeCursor {
    juce::Point<float> at{0.5f, 0.5f};
    std::optional<float> depth;
    synth::morph::ExtraCursor extra;
    bool operator==(const ShapeCursor&) const = default;
};

class ShapeListAdapter {
public:
    virtual ~ShapeListAdapter() = default;

    /** Message thread only for every member. */
    virtual std::vector<ShapeItem> getShapes() const = 0;
    /** Applies the list live. It is not an undo step by itself: bracket edits with beginEdit/endEdit. */
    virtual void setShapes(const std::vector<ShapeItem>& shapes) = 0;
    /** Changes whenever the list changes, whoever changed it (undo, a preset load, another view). */
    virtual int getGeneration() const = 0;
    /** Remembers the current state; endEdit records one undo step from it to now (none when nothing changed). */
    virtual void beginEdit() = 0;
    virtual void endEdit() = 0;
    virtual int getMaxShapes() const = 0;
    /** Whether the last item may be deleted. */
    virtual bool canBeEmpty() const { return false; }
    /** A new shape for map position (x, y), e.g. a copy of the blend there. */
    virtual ShapeItem makeShapeAt(float x, float y) const = 0;
    /** What plays with the cursor at `cursor`, at every point of the table the module plays it from. To draw, not to
     * store: it has far more points than a shape may keep, always at the same places, so a moving blend never jumps. */
    virtual LfoCustomWave blendCurveAt(const ShapeCursor& cursor) const = 0;
    /** The blend that plays now. */
    LfoCustomWave blendCurve() const { return blendCurveAt(readCursor()); }
    /** The cursor as it plays: every direction, modulation included. */
    ShapeCursor readCursor() const {
        ShapeCursor cursor;
        if (!hasCursor())
            return cursor;
        cursor.at = getCursor();
        if (is3D())
            cursor.depth = getCursorDepth();
        cursor.extra.mask = directionsOn();
        for (int i = 0; i < synth::morph::kExtraDirections; ++i)
            cursor.extra.value[(size_t)i] = getCursorDepth(i + 1);
        return cursor;
    }

    /** True while an undo or redo is applying; restoreSerial() advances once per finished step. Both are 0/false
     *  for an adapter with no undo. */
    virtual bool isRestoring() const { return false; }
    virtual int restoreSerial() const { return 0; }
    /** Runs a new edit (one that records its own step) with the motion of an undo: isRestoring() is true inside and
     *  restoreSerial() advances, so what it changes glides. With no undo it just runs. */
    virtual void applyAsRestore(const std::function<void()>& edit) { edit(); }

    virtual bool hasCursor() const { return false; }
    virtual juce::Point<float> getCursor() const { return {0.5f, 0.5f}; }
    virtual void setCursor(juce::Point<float>) {}
    virtual void beginCursorGesture() {}
    virtual void endCursorGesture() {}

    /** The map's third direction: on only for a module that has it switched on. Depth values are 0..1. */
    virtual bool is3D() const { return false; }
    /** Hidden axis 0 is depth (Morph Z), 1..3 are Morph 4..6. The cursor's place on it as the sound plays it. */
    virtual float getCursorDepth(int /*axis*/ = 0) const { return 0.5f; }
    /** Writes that knob; inside a depth gesture, or one gesture of its own. */
    virtual void setCursorDepth(float, int /*axis*/ = 0) {}
    virtual void beginDepthGesture(int /*axis*/ = 0) {}
    virtual void endDepthGesture() {}
    /** The switched-on Morph 4..6 (bit 0 is Morph 4), whatever the shape count; 0 while 3D is off. */
    virtual unsigned directionsOn() const { return 0; }
    /** Switches Morph 4 + `direction` on or off as one undo step. */
    virtual void setDirectionOn(int /*direction*/, bool /*on*/) {}

    /** The guides the curve is drawn over; none unless overridden (defined in ShapeListEditor.cpp). */
    virtual std::optional<curvegrid::AxisGuides> getAxisGuides() const;
    /** The grid the curve can snap to; none means the window shows no grid control. */
    virtual std::optional<ShapeGridOffer> getGridOffer() const { return std::nullopt; }
    /** Names the kind of list in the settings the window remembers its choices under ("lfo", "filter"). */
    virtual juce::String getPreferenceKind() const { return {}; }
    /** Where those choices are kept; null remembers nothing. */
    virtual juce::ApplicationProperties* getApplicationProperties() const { return nullptr; }
    /** Whether the window offers a live spectrum behind the curve (the Filter's). */
    virtual bool hasSpectrum() const { return false; }
    /** Reads the newest audio and returns the smoothed spectrum (FilterSpectrumAnalyser's points, dB, log frequency
     *  from the curve's left edge to its right), or null when there is none. */
    virtual const std::vector<float>* updateSpectrum() { return nullptr; }
    /** Whether the window can draw the filter's live frequency response over the curve while the morph cursor is the
     *  selection (the Filter's). */
    virtual bool hasResponse() const { return false; }
    /** The response now, in dB on the curve's own log-frequency grid (point i of n is x = i / (n - 1)), with the
     *  morph cursor, Shift, Depth, Cutoff and Resonance applied: the same curve as the card's Show response. */
    virtual std::vector<float> responseDb() const { return {}; }
    virtual std::vector<ShapeStartFrom> getStartFrom() const { return {}; }
    /** The built-in shapes Four corners fills an empty corner with, most wanted first. */
    virtual std::vector<ShapeStartFrom> getCornerFills() const { return {}; }
    virtual ShapeDrawRange getDrawRange() const { return {}; }
    virtual juce::String getWindowTitle() const = 0;

    /** Per-note settings ("Notes move the cursor"). An adapter without them shows no per-note controls. */
    virtual bool hasPerNote() const { return false; }
    virtual MorphPerNote getPerNote() const { return {}; }
    /** Applies the settings live. Like setShapes, not an undo step by itself: bracket with beginEdit/endEdit. */
    virtual void setPerNote(const MorphPerNote&) {}
    /** Whether notes can be told apart: the Pitch input state. An adapter without per-note needs reports Connected. */
    virtual PitchInput pitchInput() const { return PitchInput::Connected; }
    /** Whether `mode` does nothing without a Pitch cable. */
    virtual bool needsPitch(MorphPerNote::Mode mode) const {
        return mode == MorphPerNote::Mode::ByHand || mode == MorphPerNote::Mode::ByPitch;
    }
    /** Where the notes sounding now are on the map; none sounds unless the module plays its notes one by one. */
    virtual std::array<MorphNoteDot, 8> noteDots() const;
    /** Asks again which keys are down, for noteDots(). Called on the owner's tick: it walks the cables, so it is not
     * for every display frame. */
    virtual void pollHeldNotes() {}
    /** Applies `perNote` as ONE undo step (no beginEdit/endEdit around it). For a mode that needsPitch with the Pitch
     *  input missing, it also cables the voice chain's Pitch source to it in the same step. True when it cabled. */
    virtual bool setPerNoteConnectingPitch(const MorphPerNote& perNote) {
        beginEdit();
        setPerNote(perNote);
        endEdit();
        return false;
    }
    /** The song key the Notes grid follows; nullopt is No key (or no song). */
    virtual std::optional<MusicalScale> getSongKey() const;
    /** The pitch of the note played last through the module, in hertz; 0 before any. */
    virtual float getPlayedNoteHz() const { return 0.0f; }

    /** The curve y that is "no change" (a reference line the fill runs down to). */
    virtual float getReferenceLevel() const { return 0.5f; }

protected:
    /** `dots` with only the voices of `held` sounding; all of them when it is nullopt. */
    static std::array<MorphNoteDot, 8> onlyHeld(std::array<MorphNoteDot, 8> dots, std::optional<unsigned> held);
};

} // namespace synth::ui
