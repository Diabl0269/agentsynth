// PianoRollComponent — painting: the grid/keyboard/note rendering (paint()), the header row's chip
// glyphs, and the local playhead line (TimelinePlayheadOverlay::LocalPlayheadClient — see the
// header's class comment for why the roll draws its own playhead instead of the panel-wide
// overlay). The class itself is declared in PianoRollComponent.h; sibling PianoRoll<Concern>.cpp
// units in this directory hold the rest (construction/geometry, scale assist, edit tools, audition,
// clipboard, mouse, zoom).

#include "PianoRollComponent.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/HearNotes.h"
#include "UI/PianoRoll/NoteGlide.h"
#include "UI/Timeline/EdgeScrollTimer.h"
#include "UI/Timeline/SectionLimitHint.h"

#include "PianoRollInternal.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/ClipEditorHeader.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

using namespace synth::ui::detail;

//==============================================================================
// ---- Painting ----

void PianoRollComponent::paint(juce::Graphics& g) {
    using namespace synth::theme;
    g.fillAll(themeOf(*this).colors.bg0);

    if (doc_ == nullptr || !clipId_.isValid())
        return;

    paintGrid(g);
    // Over the notes (both are about a note that is there or about to be), still under the keys
    // column and the header so everything is clipped by the same gutter.
    paintDrawPreview(g);
    paintCopyGhosts(g);
    paintGrooveGhosts(g);
    paintSplitPreview(g);
    paintFocusedNoteRing(g);
    // Before the keys column and the header, so both clip the line the same way they clip a note
    // that has scrolled off to the left.
    paintPlayhead(g);
    paintKeysColumn(g);
    paintHeader(g);

    if (dragMode_ == DragMode::Marquee)
        paintMarquee(g);
    limitHint_->paint(g);
}

PianoRollComponent::LineRange PianoRollComponent::visibleLineRange(double spacingBeats) const noexcept {
    LineRange range;
    // The shared density guard: too dense to read means this level is dropped entirely, never
    // drawn as a wall of touching pixels (see gridLevelIsReadable).
    if (!gridLevelIsReadable(spacingBeats, rollView_.pixelsPerBeat))
        return range;

    const auto grid = gridRegion();
    if (grid.isEmpty())
        return range;

    constexpr double kEps = 1.0e-9;
    const double leftBeat = xToBeat((double)grid.getX());
    const double rightBeat = xToBeat((double)grid.getRight());
    range.first = (long long)std::ceil(leftBeat / spacingBeats - kEps);
    range.last = (long long)std::floor(rightBeat / spacingBeats + kEps);
    return range;
}

int PianoRollComponent::getGridLineCountForTest(double spacingBeats) const noexcept {
    return visibleLineRange(spacingBeats).count();
}

void PianoRollComponent::paintGridLines(juce::Graphics& g, juce::Colour lineColour, juce::Colour background) {
    const auto grid = gridRegion();
    const float top = (float)grid.getY();
    const float bottom = (float)grid.getBottom();

    // Faintest level first so a bar line always wins a pixel it shares with a beat or sub-beat line.
    // Every level's colour comes from the ONE shared policy (TimelineClipLaneArea.h) rather than a
    // local alpha, so bar >= beat >= subdivision holds here and on the lanes by construction, and
    // the sub-beat level is a readable hint rather than the near-invisible hairline it used to be on
    // dark themes.
    const auto drawLevel = [&](double spacingBeats, GridLineLevel level) {
        const auto range = visibleLineRange(spacingBeats);
        if (range.count() == 0)
            return;
        g.setColour(gridLineColourFor(level, lineColour, background));
        for (long long i = range.first; i <= range.last; ++i) {
            const int x = (int)std::llround(beatToX((double)i * spacingBeats));
            if (x < grid.getX() || x > grid.getRight())
                continue;
            g.drawVerticalLine(x, top, bottom);
        }
    };

    // BEAT lines are drawn unconditionally (subject only to the density guard), including when the
    // snap division is COARSER than a beat — Snap::Bar/Whole/Half must not cost the user the beat
    // grid they read tempo from. The subdivision level is the chosen division and only exists when it
    // is finer than a beat; visibleLineRange drops it when its lines would land under ~3 px apart.
    //
    // drawnGridBeats(), NOT currentGridBeats(): the RAW division, so switching snap OFF no longer
    // erases the sub-beat lines. It used to, and that was backwards — free-hand editing is exactly
    // when the user needs to SEE the grid they are placing notes against. Snap decides whether edits
    // are magnetic; it has no business deciding what the canvas shows. Only Snap::Off (no division
    // chosen at all) has no sub-beat level, which is what the > 0.0 test still covers.
    const double division = drawnGridBeats();
    if (TimelineViewState::linesFallOffBeats(division))
        drawLevel(division, GridLineLevel::Subdivision);
    drawLevel(1.0, GridLineLevel::Beat);
    if (!rollView_.barsVary()) {
        drawLevel(currentBeatsPerBar(), GridLineLevel::Bar);
        return;
    }
    g.setColour(gridLineColourFor(GridLineLevel::Bar, lineColour, background));
    synth::forEachBar(rollView_.meter, currentBeatsPerBar(), rollView_.firstVisibleBeat,
                      rollView_.firstVisibleBeat + (double)grid.getWidth() / rollView_.pixelsPerBeat,
                      [&](std::int64_t, double barBeat, double) {
                          const int x = (int)std::llround(beatToX(barBeat));
                          if (barBeat >= 0.0 && x >= grid.getX() && x <= grid.getRight())
                              g.drawVerticalLine(x, top, bottom);
                      });
}

void PianoRollComponent::paintGrid(juce::Graphics& g) {
    using namespace synth::theme;
    const auto& c = themeOf(*this).colors;
    const auto whiteRow = c.bg1;
    const auto blackRow = c.surfaceHi;
    const auto rowSep = c.border;
    const auto dimColour = c.bg0;

    const int width = getWidth();
    const int height = canvasBottom(); // the grid ends where the velocity strip (if shown) begins
    const int rowHeight = std::max(1, (int)pixelsPerSemitone_);
    const int visibleRows = std::max(0, (height - canvasTop()) / rowHeight) + 2;
    const long long totalRows = (long long)visiblePitches_.size();
    if (totalRows > 0) {
        const long long firstRow = (long long)nearestVisibleRowIndex(firstVisiblePitch_);
        // A scale change fading: every pitch is walked, each at its drawn place and opacity (a row the filter
        // hides slides into its neighbour while it fades; see ScaleFade). At rest only the rows in view.
        const bool fading = scaleFade_.active;
        for (int i = fading ? 0 : -1; i <= (fading ? 127 : visibleRows); ++i) {
            const long long row = firstRow - i;
            if (!fading && (row < 0 || row >= totalRows))
                continue;
            const int pitch = fading ? i : visiblePitches_[(size_t)row];
            const auto shown = shownRowFor(pitch);
            const int y =
                fading ? canvasTop() + (int)std::llround((double)shown.rel * pixelsPerSemitone_) : yForPitch(pitch);
            if (fading && (shown.alpha <= 0.0f || y + rowHeight < canvasTop() || y > height))
                continue;
            g.setColour((isBlackKeyPitchClass(((pitch % 12) + 12) % 12) ? blackRow : whiteRow)
                            .withMultipliedAlpha(shown.alpha));
            g.fillRect(0, y, width, rowHeight);
            g.setColour(rowSep.withAlpha(0.35f * shown.alpha));
            g.drawHorizontalLine(y, 0.0f, (float)width);
        }
    }

    // Vertical lines at the CURRENT snap division (lightest), beats (medium) and bars (strongest) —
    // pure state, redrawn whenever the snap selector changes because the panel repaints us then.
    // dimColour is bg0, the same fill paint() puts down behind everything, and is what the shared
    // policy contrasts the lines against.
    paintGridLines(g, rowSep, dimColour);

    const auto* clip = doc_->getClip(clipId_);
    if (clip == nullptr)
        return;

    // Dim the part of the grid outside [clipStart, clipEnd) — notes can only exist inside the
    // clip, so anything outside it is never editable.
    const float top = (float)canvasTop();
    const float bottom = (float)height;
    const float startX = (float)beatToX(clip->startBeat);
    const float endX = (float)beatToX(clip->startBeat + clip->lengthBeats);
    g.setColour(dimColour.withAlpha(0.55f));
    if (startX > 0.0f)
        g.fillRect(juce::Rectangle<float>(0.0f, top, juce::jlimit(0.0f, (float)width, startX), bottom - top));
    if (endX < (float)width) {
        const float clampedEnd = juce::jlimit(0.0f, (float)width, endX);
        g.fillRect(juce::Rectangle<float>(clampedEnd, top, (float)width - clampedEnd, bottom - top));
    }

    for (const auto& note : clip->notes)
        paintNote(g, note);
    noteGlide_->presence().forEachLeaving([this, &g](const synth::MidiNote& note, bool) { paintNote(g, note); });
}

void PianoRollComponent::paintNote(juce::Graphics& g, const synth::MidiNote& note) {
    const auto* clip = doc_->getClip(clipId_); // guaranteed non-null by paintGrid's caller
    const auto geom = effectiveGeometryFor(note);
    auto rect = computeNoteRect(clip->startBeat + geom.startBeat, geom.lengthBeats, geom.pitch);
    if (scaleFade_.active) // a scale change moving the rows: the note rides its row
        rect.setY(canvasTop() + (int)std::llround((double)shownRowFor(geom.pitch).rel * pixelsPerSemitone_));
    else if (noteGlide_->isGliding()) // a function or an undo easing the pitch: up is a smaller y
        rect.translate(0, -(int)std::llround(noteGlide_->offsetFor(note.id).pitch * pixelsPerSemitone_));
    if (rect.getRight() < 0 || rect.getX() > getWidth())
        return; // cheap offscreen cull, same reasoning as TimelineClipLaneArea::paintClip

    const bool selected = selection_.contains(note.id) || noteGlide_->presence().wasSelected(note.id);
    // geom.pitch/geom.velocity (not note.pitch/note.velocity) so a mid-drag move or velocity scrub
    // is coloured by what is actually being previewed — including the out-of-scale colour, if the
    // drag has carried the note out of the active scale.
    const auto paint = resolveNoteColourFor(geom.pitch, geom.velocity, selected, note.muted);
    const auto look = noteGlide_->presence().lookFor(note.id);
    if (look.scale <= 0.0f || look.alpha <= 0.0f)
        return;
    auto bodyBounds = rect.toFloat().reduced(0.5f, 1.0f);
    bodyBounds =
        bodyBounds.withSizeKeepingCentre(bodyBounds.getWidth() * look.scale, bodyBounds.getHeight() * look.scale);

    // The muted dimming (desaturate + lower alpha, see NoteColour.h's kMutedNote* constants) is
    // baked into `paint` already — a muted note still gets exactly this same fill+outline paint,
    // just dimmed, so its selection halo survives the dimming the same way it always has.
    g.setColour(paint.fill.withMultipliedAlpha(look.alpha));
    g.fillRoundedRectangle(bodyBounds, 2.0f);
    g.setColour(paint.border.withMultipliedAlpha(look.alpha));
    g.drawRoundedRectangle(bodyBounds, 2.0f, selected ? 2.0f : 1.0f);
}

void PianoRollComponent::paintDrawPreview(juce::Graphics& g) {
    if (dragMode_ != DragMode::DrawNew || drawLengthBeats_ <= 0.0)
        return;
    const auto* clip = doc_->getClip(clipId_);
    if (clip == nullptr)
        return;

    const auto accent = synth::theme::themeOf(*this).colors.accent;

    const auto rect = computeNoteRect(clip->startBeat + drawStartBeat_, drawLengthBeats_, drawPitch_);
    const auto bounds = rect.toFloat().reduced(0.5f, 1.0f);
    g.setColour(accent.withAlpha(0.25f));
    g.fillRoundedRectangle(bounds, 2.0f);
    g.setColour(accent.withAlpha(0.8f));
    g.drawRoundedRectangle(bounds, 2.0f, 1.0f);
}

void PianoRollComponent::paintSplitPreview(juce::Graphics& g) {
    if (!hasSplitPreview_)
        return;
    const auto* clip = doc_->getClip(clipId_);
    const auto* note = doc_->getNote(splitPreviewNote_);
    if (clip == nullptr || note == nullptr)
        return;

    const auto accent = synth::theme::themeOf(*this).colors.accent;

    const float x = (float)beatToX(clip->startBeat + splitPreviewBeat_);
    const float y = (float)yForPitch(note->pitch);
    g.setColour(accent);
    g.fillRect(x - 0.5f, y, 1.0f, (float)std::max(1, (int)pixelsPerSemitone_));
}

void PianoRollComponent::paintPlayhead(juce::Graphics& g) {
    if (!hasPlayheadX_)
        return; // nothing has told us where the transport is yet

    clipLoop_->paintPlayhead(g, gridRegion(), kPlayheadLineWidth, synth::theme::themeOf(*this).colors.accent,
                             getPlayheadLineX(), [this](double beat) { return beatToX(beat); });
}

void PianoRollComponent::paintKeysColumn(juce::Graphics& g) {
    using namespace synth::theme;
    const auto& c = themeOf(*this).colors;
    const auto whiteKey = c.pianoKeyWhite;
    const auto blackKey = c.pianoKeyBlack;
    const auto sep = c.border;
    // The SAME token every other "this control is switched on" state in the timeline uses (the
    // edit-tool strip, the follow-playhead button, the roll's own Snap chip), so a held key reads
    // as lit rather than as a differently-coloured key.
    const auto pressed = c.toolActive;

    // White fills the FULL column width first; every black-key row then overlays a narrower rect
    // flush left, leaving its own right portion showing the white fill underneath — the "gap
    // between black keys" a real keyboard shows when viewed side-on.
    g.setColour(whiteKey);
    g.fillRect(keysColumnBounds_);

    const int rowHeight = std::max(1, (int)pixelsPerSemitone_);
    // The label font SCALES with the row height rather than sitting fixed at the theme's micro
    // size: at the default 10px row a flat ~8.5px caption was unreadably small, and it stayed that
    // size at every zoom level, so a taller row from zooming in never bought a bigger label.
    // Clamped to [9, 13] — the floor matches keyLabelFor's own "too short a row for a per-key
    // label" cutoff (rowHeightPx < 9, below which every label collapses to C-only regardless of
    // this font size), and the ceiling brackets the theme's `type.label` token (10.5 — "knob
    // names, port labels, section heads", the nearest built-in size above `micro`) so a tall,
    // zoomed-in row reads like every other themed label instead of growing past it.
    const float labelFontPx = juce::jlimit(9.0f, 13.0f, (float)rowHeight - 3.0f);
    const int visibleRows = std::max(0, keysColumnBounds_.getHeight() / rowHeight) + 2;
    const int blackWidth = blackKeyInsetForTest();
    const long long totalRows = (long long)visiblePitches_.size();
    if (totalRows == 0) {
        g.setColour(sep);
        g.drawVerticalLine(keysColumnBounds_.getRight() - 1, (float)keysColumnBounds_.getY(),
                           (float)keysColumnBounds_.getBottom());
        return;
    }
    const long long firstRow = (long long)nearestVisibleRowIndex(firstVisiblePitch_);

    const bool fading = scaleFade_.active; // as in paintGrid: every pitch at its drawn place and opacity
    for (int i = fading ? 0 : -1; i <= (fading ? 127 : visibleRows); ++i) {
        const long long row = firstRow - i;
        if (!fading && (row < 0 || row >= totalRows))
            continue;
        const int pitch = fading ? i : visiblePitches_[(size_t)row];
        const int pitchClass = ((pitch % 12) + 12) % 12;
        const auto shown = shownRowFor(pitch);
        const int y =
            fading ? canvasTop() + (int)std::llround((double)shown.rel * pixelsPerSemitone_) : yForPitch(pitch);
        if (fading &&
            (shown.alpha <= 0.0f || y + rowHeight < keysColumnBounds_.getY() || y > keysColumnBounds_.getBottom()))
            continue;
        const bool layer = shown.alpha < 0.999f; // the row's opacity, applied to everything it draws
        if (layer)
            g.beginTransparencyLayer(shown.alpha);
        const juce::Rectangle<int> rowRect(keysColumnBounds_.getX(), y, keysColumnBounds_.getWidth(), rowHeight);
        const bool isBlack = isBlackKeyPitchClass(pitchClass);
        // A key held down by the pointer (see beginKeysColumnPress) paints in the lit token instead of
        // its own fill — over the key's OWN rect, so a black key lights up only across its narrower
        // flush-left area and the white showing through beside it stays white. keyFill is reassigned
        // too, not just the drawn colour, so labelColourFor still contrasts against what is actually
        // underneath the text.
        const bool keyHeld = keysColumnPressing_ && pitch == keysColumnPitch_;
        const juce::Colour keyFill = keyHeld ? pressed : (isBlack ? blackKey : whiteKey);
        if (isBlack) {
            g.setColour(keyFill);
            g.fillRect(rowRect.getX(), rowRect.getY(), blackWidth, rowRect.getHeight());
        } else if (keyHeld) {
            g.setColour(keyFill);
            g.fillRect(rowRect);
        }

        // A real keyboard's only FULL-width key separators are between the two white-key pairs
        // with no black key between them (E/F, B/C) — every other boundary gets a subtler hint,
        // since a black key already does most of the visual separating there.
        const bool fullWidthSep = (pitchClass == 4 || pitchClass == 11); // boundary above E, above B
        g.setColour(sep.withAlpha(fullWidthSep ? 0.5f : 0.15f));
        g.drawHorizontalLine(y, (float)rowRect.getX(), (float)rowRect.getRight());

        const auto label = keyLabelFor(pitch, keyLabelMode_, rowHeight);
        if (label.isNotEmpty()) {
            // labelColourFor contrasts against THIS row's own keyFill — never a single colour
            // shared by both key colours. The drawn RECT matters just as much as the colour: a
            // sharp (black-key) label is confined to the black key's own (narrower, flush-left)
            // rect rather than the full column width. Right-aligning across the full column would
            // draw part of a light "contrasts against black" colour over the WHITE fill showing
            // through past the black key's right edge — light-on-light, nearly invisible (see
            // labelColourFor's comment). A natural (white-key) label still uses the full column:
            // white fills it edge to edge, so there is no second fill for the label to straddle.
            const juce::Rectangle<int> labelRect =
                isBlack ? juce::Rectangle<int>(rowRect.getX(), rowRect.getY(), blackWidth, rowRect.getHeight())
                              .reduced(3, 0)
                        : rowRect.reduced(3, 0);
            g.setColour(labelColourFor(keyFill));
            g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), labelFontPx, juce::Font::plain));
            g.drawText(label, labelRect, juce::Justification::centredRight, false);
        }
        if (layer)
            g.endTransparencyLayer();
    }

    g.setColour(sep);
    g.drawVerticalLine(keysColumnBounds_.getRight() - 1, (float)keysColumnBounds_.getY(),
                       (float)keysColumnBounds_.getBottom());
}

void PianoRollComponent::paintHeader(juce::Graphics& g) {
    using namespace synth::theme;
    const auto& theme = themeOf(*this);
    const auto& c = theme.colors;
    const auto bg = c.surface;
    const auto border = c.border;
    const auto mutedText = c.textMuted;
    const float cornerRadius = theme.metrics.cornerRadiusSmall;
    // The header's drawn button labels ("Clips", "Q", "Scale") used to share the theme's micro
    // size (~8.5px) with the keys column's captions — unreadably small for text meant to be READ
    // rather than glanced at as a row hint. Bumped to the theme's next size up: TimelineTransportBar
    // uses exactly this `type.value + 1.0f` expression (~11px) for its own drawn text (the tempo/
    // position readout), so this reuses that precedent rather than inventing a second "one size
    // above micro" constant. The header stays 20px tall and every button rect is reduced to ~16px,
    // comfortably clearing an 11px font with room to spare.
    const float buttonFontPx = theme.type.value + 1.0f;

    g.setColour(bg);
    g.fillRect(0, 0, getWidth(), kToolbarHeight);
    g.setColour(border);
    g.drawHorizontalLine(kToolbarHeight - 1, 0.0f, (float)getWidth());

    // Every drawn header control is the shared chip (synth::theme::paintChip), so "Clips"/"Q"/"Scale" read
    // as buttons and look like every other chip in the app. Raised: the header strip itself is filled with
    // `surface`, and a chip in the SAME colour as what is behind it would be invisible. The active fill is
    // toolActive, the token the timeline's edit-tool strip and follow-playhead button use for their lit
    // state, so "this control is switched on" reads identically everywhere in the timeline. Returns the
    // fill actually painted, so the caller's text/glyph colour can contrast against THAT.
    const auto paintHeaderChip = [&](juce::Rectangle<int> bounds, bool active, bool hovered) {
        ChipState state;
        state.hovered = hovered;
        state.active = active;
        state.raised = true;
        return paintChip(g, bounds.toFloat(), theme, state);
    };

    // The shared left end of both clip editors: the Clips chip, then the clip's name (up to the view switch or, off a
    // Drum Kit track, the first chip).
    paintClipsBackChip(g, theme, backButtonBounds_, hoveredHeaderButton_ == HeaderButtonId::Back);
    if (const auto* clip = doc_ != nullptr ? doc_->getClip(clipId_) : nullptr) {
        const int left = clipEditorNameLeft(backButtonBounds_);
        const bool switchShown = drumKitTrack_ && viewSwitch_->getWidth() > 0;
        const int right = (switchShown ? viewSwitch_->getX() : quantiseButtonBounds_.getX()) - 4;
        paintClipEditorName(g, theme, {left, 0, right - left, kToolbarHeight}, clip->name);
    }

    // QUANTISE (note starts -> grid): an ACTION, never lit, but dimmed when it would do nothing (no
    // division chosen, or an empty clip). The momentary press flash — ended by the one-shot timer in
    // timerCallback() — sits ON TOP of whichever base fill is showing, so every press is acknowledged
    // even when the click is a no-op.
    const auto quantiseFill =
        paintHeaderChip(quantiseButtonBounds_, /*active=*/false, hoveredHeaderButton_ == HeaderButtonId::Quantise);
    if (quantiseFlash_) {
        g.setColour(c.textPrimary.withAlpha(0.25f));
        g.fillRoundedRectangle(quantiseButtonBounds_.toFloat(), cornerRadius);
    }
    drawQuantiseGlyph(g, quantiseButtonBounds_,
                      quantiseFill.contrasting(0.9f).withMultipliedAlpha(isQuantiseEnabled() ? 1.0f : 0.45f));

    // QUANTISE LENGTH (note lengths -> grid): Alt+Q's visible twin, and the length twin of the chip
    // above — same action-and-dimmed treatment, SAME isQuantiseEnabled() gate (performQuantiseLength()
    // uses it too), and the same momentary press flash.
    const auto lengthFill = paintHeaderChip(quantiseLengthButtonBounds_, /*active=*/false,
                                            hoveredHeaderButton_ == HeaderButtonId::QuantiseLength);
    if (quantiseLengthFlash_) {
        g.setColour(c.textPrimary.withAlpha(0.25f));
        g.fillRoundedRectangle(quantiseLengthButtonBounds_.toFloat(), cornerRadius);
    }
    drawQuantiseLengthGlyph(g, quantiseLengthButtonBounds_,
                            lengthFill.contrasting(0.9f).withMultipliedAlpha(isQuantiseEnabled() ? 1.0f : 0.45f));

    // QUANTISE PITCHES (note pitches -> scale): the same action-and-dimmed treatment, and a glyph
    // that differs from the one above on the AXIS it snaps along — horizontal blocks onto vertical
    // gridlines up there, a note head onto horizontal rows here.
    const auto pitchFill = paintHeaderChip(quantisePitchButtonBounds_, /*active=*/false,
                                           hoveredHeaderButton_ == HeaderButtonId::QuantisePitches);
    drawQuantisePitchGlyph(g, quantisePitchButtonBounds_,
                           pitchFill.contrasting(0.9f).withMultipliedAlpha(isPitchQuantiseEnabled() ? 1.0f : 0.45f));

    // GROOVE: a word, like Scale and Humanize (a glyph for "swing" would be a guess); an action that opens its menu.
    const auto grooveFill =
        paintHeaderChip(grooveButtonBounds_, /*active=*/false, hoveredHeaderButton_ == HeaderButtonId::Groove);
    g.setColour(grooveFill.contrasting(0.9f).withMultipliedAlpha(isQuantiseEnabled() ? 1.0f : 0.45f));
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), buttonFontPx, juce::Font::plain));
    g.drawText("Groove", grooveButtonBounds_, juce::Justification::centred, false);

    const auto* openClip = doc_ != nullptr && clipId_.isValid() ? doc_->getClip(clipId_) : nullptr;
    const bool hasNotes = openClip != nullptr && !openClip->notes.empty();
    // FUNCTIONS: a word too (the menu of everyday note fixes); an action that opens its menu.
    const auto functionsFill =
        paintHeaderChip(functionsButtonBounds_, /*active=*/false, hoveredHeaderButton_ == HeaderButtonId::Functions);
    g.setColour(functionsFill.contrasting(0.9f).withMultipliedAlpha(hasNotes ? 1.0f : 0.45f));
    g.drawText("Functions", functionsButtonBounds_, juce::Justification::centred, false);

    // Scale button: keeps its word, because "Scale" is the one label here that names a NOUN (a panel)
    // rather than a verb, and a glyph for "the scale picker" would be a guess. Lit state tracks the
    // LOGICAL target (scalePanelVisible_ — what the panel is animating TOWARDS) rather than the child
    // component's own on-screen flag, which stays true for the whole close slide too.
    const auto scaleFill =
        paintHeaderChip(scaleButtonBounds_, scalePanelVisible_, hoveredHeaderButton_ == HeaderButtonId::Scale);
    g.setColour(scaleFill.contrasting(0.9f));
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), buttonFontPx, juce::Font::plain));
    g.drawText("Scale", scaleButtonBounds_, juce::Justification::centred, false);

    // SHOW ONLY SCALE NOTES: a toggle, so it paints lit like Snap does. Dimmed with no scale chosen —
    // the flag is still remembered (arm it first, pick the scale second), it simply has no visible
    // effect yet, and saying so is better than a control that looks live and does nothing.
    const auto filterFill = paintHeaderChip(scaleFilterButtonBounds_, isScaleFilterOn(),
                                            hoveredHeaderButton_ == HeaderButtonId::ScaleFilter);
    drawScaleFilterGlyph(
        g, scaleFilterButtonBounds_,
        filterFill.contrasting(0.9f).withMultipliedAlpha(activeScaleForOpenClip().has_value() ? 1.0f : 0.45f));

    // VELOCITY (a toggle, lit while the strip is shown) and HUMANIZE (an action that opens its
    // amount menu). Words, like "Scale": each names a thing, and a glyph for either would be a guess.
    // One outline round the Velocity chip, the Humanize chip and the value box, with "Set" captioning
    // the box ("Set [ 100 ]"). Drawn first so the chips sit inside it; it is not a hit target.
    g.setColour(border);
    g.drawRoundedRectangle(velocityGroupBounds_.toFloat().reduced(0.5f), cornerRadius + 2.0f, 1.0f);
    g.setColour(mutedText);
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), buttonFontPx, juce::Font::plain));
    g.drawText("Set", velocityCaptionBounds_, juce::Justification::centredLeft, false);
    const auto velocityFill =
        paintHeaderChip(velocityChipBounds_, velocityLaneVisible_, hoveredHeaderButton_ == HeaderButtonId::Velocity);
    g.setColour(velocityFill.contrasting(0.9f));
    g.drawText("Velocity", velocityChipBounds_, juce::Justification::centred, false);
    const auto humanizeFill =
        paintHeaderChip(humanizeChipBounds_, /*active=*/false, hoveredHeaderButton_ == HeaderButtonId::Humanize);
    g.setColour(humanizeFill.contrasting(0.9f));
    g.drawText("Humanize", humanizeChipBounds_, juce::Justification::centred, false);
}

//==============================================================================
// ---- Header chip glyphs ----
//
// All four are pure drawing against the chip's rect: no theme lookup (the caller resolves the colour
// against the fill it actually painted), no state, no font. Stroke widths are fixed at 1.0-1.6 px
// because these are ~16x16 px chips — a themed line-width token would round to the same pixel and
// only add a way for them to disagree with each other.

void PianoRollComponent::drawQuantiseGlyph(juce::Graphics& g, juce::Rectangle<int> chip, juce::Colour colour) {
    // Note blocks LANDED on VERTICAL gridlines: two faint full-height lines, and two small filled
    // blocks sitting flush on them at different heights. The axis is the whole point — this verb moves
    // notes horizontally in time, so the grid it snaps to is vertical.
    const auto area = chip.toFloat().reduced(3.5f, 3.0f);
    if (area.getWidth() < 5.0f || area.getHeight() < 5.0f)
        return;

    const float leftLine = area.getX() + area.getWidth() * 0.22f;
    const float rightLine = area.getX() + area.getWidth() * 0.72f;
    g.setColour(colour.withMultipliedAlpha(0.45f));
    g.fillRect(juce::Rectangle<float>(leftLine, area.getY(), 1.0f, area.getHeight()));
    g.fillRect(juce::Rectangle<float>(rightLine, area.getY(), 1.0f, area.getHeight()));

    // Flush-LEFT on each line (their leading edge is what a start quantise aligns), and vertically
    // staggered so the pair reads as two separate notes rather than one bar.
    const float blockW = juce::jmax(3.0f, area.getWidth() * 0.28f);
    const float blockH = juce::jmax(2.0f, area.getHeight() * 0.26f);
    g.setColour(colour);
    g.fillRect(juce::Rectangle<float>(leftLine, area.getY() + area.getHeight() * 0.12f, blockW, blockH));
    g.fillRect(juce::Rectangle<float>(rightLine, area.getBottom() - area.getHeight() * 0.12f - blockH, blockW, blockH));
}

void PianoRollComponent::drawQuantiseLengthGlyph(juce::Graphics& g, juce::Rectangle<int> chip, juce::Colour colour) {
    // ONE note block with its TRAILING edge snapping onto a single vertical gridline, plus a short
    // arrow pushing that edge onto the line — the length twin of drawQuantiseGlyph's glyph, and
    // deliberately NOT that same shape: one block instead of two, and the marked edge is the block's
    // right (end) edge rather than its left (start) edge, since this verb resizes a note's END, never
    // moves its start.
    const auto area = chip.toFloat().reduced(3.0f, 3.5f);
    if (area.getWidth() < 6.0f || area.getHeight() < 5.0f)
        return;

    const float gridX = area.getRight() - 1.0f;
    g.setColour(colour.withMultipliedAlpha(0.45f));
    g.fillRect(juce::Rectangle<float>(gridX, area.getY(), 1.0f, area.getHeight()));

    // The block sits flush on the gridline at its right edge and reaches back toward the chip's left
    // edge, vertically centred — a single wide bar, unlike the two staggered small blocks to its left.
    const float blockH = juce::jmax(3.0f, area.getHeight() * 0.42f);
    const float blockY = area.getCentreY() - blockH * 0.5f;
    const float blockW = juce::jmax(4.0f, area.getWidth() * 0.62f);
    g.setColour(colour);
    g.fillRect(juce::Rectangle<float>(gridX - blockW, blockY, blockW, blockH));

    // A short arrow above the block, pointing at the gridline it just snapped to — the "pushed into
    // place" cue drawQuantisePitchGlyph's downward arrow gives the pitch verb, rotated to this verb's
    // own axis (horizontal, toward the line rather than down onto a row).
    const float arrowY = blockY - 3.0f;
    const float arrowSpan = juce::jmax(3.0f, area.getWidth() * 0.22f);
    if (arrowY > area.getY()) {
        g.fillRect(juce::Rectangle<float>(gridX - arrowSpan, arrowY - 0.5f, arrowSpan, 1.0f));
        juce::Path head;
        const float halfSpan = juce::jmax(1.2f, arrowSpan * 0.4f);
        head.addTriangle(gridX - halfSpan, arrowY - halfSpan, gridX - halfSpan, arrowY + halfSpan, gridX, arrowY);
        g.fillPath(head);
    }
}

void PianoRollComponent::drawQuantisePitchGlyph(juce::Graphics& g, juce::Rectangle<int> chip, juce::Colour colour) {
    // A note head landing on a HORIZONTAL row, with a down arrow pushing it there: three faint row
    // lines, a filled ellipse on the bottom one, an arrow above it. Same "snapped onto the grid" idea
    // as the chip to its left, rotated 90 degrees — which is exactly the difference between the two
    // verbs, and the reason a viewer can tell them apart without the tooltip.
    const auto area = chip.toFloat().reduced(3.0f, 3.0f);
    if (area.getWidth() < 5.0f || area.getHeight() < 6.0f)
        return;

    const float rowSpacing = area.getHeight() / 3.0f;
    g.setColour(colour.withMultipliedAlpha(0.45f));
    for (int i = 1; i <= 3; ++i)
        g.fillRect(
            juce::Rectangle<float>(area.getX(), area.getY() + rowSpacing * (float)i - 0.5f, area.getWidth(), 1.0f));

    const float headW = juce::jmax(3.5f, area.getWidth() * 0.46f);
    const float headH = juce::jmax(2.5f, rowSpacing * 0.9f);
    const float headY = area.getY() + rowSpacing * 3.0f - headH * 0.5f;
    g.setColour(colour);
    g.fillEllipse(area.getX(), headY, headW, headH);

    // The arrow shares the note head's x centre and points DOWN at it, so the glyph reads as one
    // motion rather than two unrelated marks.
    const float ax = area.getX() + headW * 0.5f;
    const float arrowTop = area.getY();
    const float arrowTip = headY - 1.0f;
    if (arrowTip > arrowTop) {
        g.fillRect(juce::Rectangle<float>(ax - 0.5f, arrowTop, 1.0f, arrowTip - arrowTop));
        juce::Path head;
        const float halfSpan = juce::jmax(1.5f, area.getWidth() * 0.16f);
        head.addTriangle(ax - halfSpan, arrowTip - halfSpan, ax + halfSpan, arrowTip - halfSpan, ax, arrowTip);
        g.fillPath(head);
    }
}

void PianoRollComponent::drawScaleFilterGlyph(juce::Graphics& g, juce::Rectangle<int> chip, juce::Colour colour) {
    // A FUNNEL: the one mark that reads as "filter" everywhere, and what this toggle does — it filters
    // which pitch ROWS the grid offers. Deliberately not an eye (that would say "hide/show a layer",
    // and the out-of-scale rows are removed from the row mapping, not merely made invisible) and not a
    // keyboard (indistinguishable from the keys column two pixels below it).
    const auto area = chip.toFloat().reduced(4.0f, 3.5f);
    if (area.getWidth() < 4.0f || area.getHeight() < 5.0f)
        return;

    const float mouthY = area.getY() + area.getHeight() * 0.52f;
    const float stemHalf = juce::jmax(0.75f, area.getWidth() * 0.10f);
    const float cx = area.getCentreX();

    juce::Path funnel;
    funnel.startNewSubPath(area.getX(), area.getY());
    funnel.lineTo(area.getRight(), area.getY());
    funnel.lineTo(cx + stemHalf, mouthY);
    funnel.lineTo(cx + stemHalf, area.getBottom());
    funnel.lineTo(cx - stemHalf, area.getBottom());
    funnel.lineTo(cx - stemHalf, mouthY);
    funnel.closeSubPath();

    g.setColour(colour);
    g.fillPath(funnel);
}

void PianoRollComponent::paintMarquee(juce::Graphics& g) {
    if (marqueeRect_.isEmpty())
        return;

    // SAME token recipe as GraphEditor's module-marquee band (GraphEditor.cpp
    // GraphEditor::Content::paint, "Marquee selection band", issue #156) and
    // TimelineClipLaneArea::paintMarquee: accent fill at low alpha + a brighter accent border at
    // the theme's guideLineWidth. Previously a flat white at low alpha, easy to lose against a
    // light theme's background; this keeps all three marquees moving together on a theme change.
    const auto& theme = synth::theme::themeOf(*this);
    const juce::Colour accentColour = theme.colors.accent;
    const float lineWidth = theme.metrics.guideLineWidth;

    const auto bandF = marqueeRect_.toFloat();
    g.setColour(accentColour.withAlpha(0.12f));
    g.fillRect(bandF);
    g.setColour(accentColour.withAlpha(0.80f));
    g.drawRect(bandF, lineWidth);
}

//==============================================================================
// ---- Local playhead (driven by TimelinePlayheadOverlay — no timer here) ----

int PianoRollComponent::getPlayheadLineX() const noexcept {
    // Guard rail identical to the overlay's: llround of an unbounded double is not well-behaved,
    // and nothing beyond a few screen widths can ever be visible.
    constexpr double kMaxLineXMagnitude = 1.0e7;
    return (int)std::llround(std::clamp(beatToX(playheadBeat_), -kMaxLineXMagnitude, kMaxLineXMagnitude));
}

juce::Rectangle<int> PianoRollComponent::playheadStripFor(int x) const noexcept {
    return {x - kPlayheadStripHalfWidth, 0, 2 * kPlayheadStripHalfWidth + 1, canvasBottom()};
}

// requestRepaintStrip/requestRepaintPreviewStrip/requestRepaintHeaderButtonStrip are the paint-count
// seams for the local playhead line, the Split-tool hover preview, and the header buttons' hover
// wash respectively, each counted independently by tests (a protected virtual so a test subclass can
// intercept and count calls instead of triggering a real repaint).
void PianoRollComponent::requestRepaintStrip(juce::Rectangle<int> strip) { repaint(strip); }

void PianoRollComponent::requestRepaintPreviewStrip(juce::Rectangle<int> strip) { repaint(strip); }

void PianoRollComponent::requestRepaintHeaderButtonStrip(juce::Rectangle<int> strip) { repaint(strip); }

// Public twin of headerButtonBoundsFor: the shortcut-hint overlay anchors a bubble on each painted chip
// (the chips are not child components), re-reading this each time so a resize never leaves it stale.
juce::Rectangle<int> PianoRollComponent::getHeaderChipBounds(HeaderButtonId which) const noexcept {
    return headerButtonBoundsFor(which);
}

juce::Rectangle<int> PianoRollComponent::headerButtonBoundsFor(HeaderButtonId which) const noexcept {
    switch (which) {
    case HeaderButtonId::Back:
        return backButtonBounds_;
    case HeaderButtonId::Quantise:
        return quantiseButtonBounds_;
    case HeaderButtonId::QuantiseLength:
        return quantiseLengthButtonBounds_;
    case HeaderButtonId::QuantisePitches:
        return quantisePitchButtonBounds_;
    case HeaderButtonId::Groove:
        return grooveButtonBounds_;
    case HeaderButtonId::Functions:
        return functionsButtonBounds_;
    case HeaderButtonId::ScaleFilter:
        return scaleFilterButtonBounds_;
    case HeaderButtonId::Scale:
        return scaleButtonBounds_;
    case HeaderButtonId::Velocity:
        return velocityChipBounds_;
    case HeaderButtonId::Humanize:
        return humanizeChipBounds_;
    case HeaderButtonId::None:
        break;
    }
    return {};
}

void PianoRollComponent::updateHeaderButtonHover(juce::Point<int> pos) {
    const HeaderButtonId next = headerButtonAt(pos);

    if (next == hoveredHeaderButton_)
        return; // state-change gate: hovering the SAME chip (or none) costs nothing
    const auto oldRect = headerButtonBoundsFor(hoveredHeaderButton_);
    hoveredHeaderButton_ = next;
    const auto newRect = headerButtonBoundsFor(hoveredHeaderButton_);
    if (!oldRect.isEmpty())
        requestRepaintHeaderButtonStrip(oldRect);
    if (!newRect.isEmpty())
        requestRepaintHeaderButtonStrip(newRect);
}

void PianoRollComponent::setPlayheadBeat(double absoluteBeat) {
    clipLoop_->follow(absoluteBeat);
    if (!std::isfinite(absoluteBeat))
        return;
    playheadBeat_ = absoluteBeat;

    // Follow: page-flip the roll's OWN view BEFORE the strip diff below runs, so that diff is
    // computed against the (possibly just-moved) mapping the line will actually draw at. Gated on
    // no drag being in flight and the edge-auto-scroll timer being idle — either one is already
    // steering rollView_ on its own terms, and a follow flip landing on top of it would fight the
    // gesture the user is mid-way through. Also gated on !followSuspended_ — set whenever the user
    // scrolled/zoomed the roll on their own terms, or a clip was just opened and hasn't had an
    // explicit "resume following" yet (setFollowPlayhead(true)); without it, a stale or freshly-
    // suppressed follow position would win the very next tick over both a deliberate manual scroll
    // and openClip's own fit-to-clip framing. The check costs nothing while the beat is already
    // inside the view (the common, playing-and-visible case): it returns without ever calling
    // setHorizontalView, so the zero-repaint-while-unmoved contract below is untouched — follow
    // adds no work at all until the line is about to leave the visible grid.
    if (followPlayhead_ && !followSuspended_ && dragMode_ == DragMode::None && !autoScrollTimer_->isRunning()) {
        const auto grid = gridRegion();
        if (!grid.isEmpty() && rollView_.pixelsPerBeat > 0.0) {
            const int rawX = (int)std::llround(beatToX(absoluteBeat));
            if (followMode_ == FollowMode::Smooth) {
                // Pinned at the chosen point; the sub-pixel guard keeps an unmoved view from repainting.
                const double origin =
                    followViewOrigin(FollowMode::Smooth, followPointPercent_, absoluteBeat, rollView_.firstVisibleBeat,
                                     (double)grid.getWidth() / rollView_.pixelsPerBeat);
                if (std::abs(origin - rollView_.firstVisibleBeat) * rollView_.pixelsPerBeat >= 0.5)
                    setHorizontalView(rollView_.pixelsPerBeat, origin);
            } else if (rawX < grid.getX() || rawX > grid.getRight()) {
                // Land the beat a TENTH of the visible span past the gutter rather than flush
                // against it — a beat sitting exactly on the edge would immediately re-trigger the
                // same flip on the very next tick once it advances one more sample.
                const double visibleBeats = (double)grid.getWidth() / rollView_.pixelsPerBeat;
                setHorizontalView(rollView_.pixelsPerBeat, std::max(0.0, absoluteBeat - 0.1 * visibleBeats));
            }
        }
    }

    const int x = getPlayheadLineX();
    // The FIRST beat after an open is a real change (there is no line on screen yet), so it costs
    // exactly one strip. Every later beat that lands on the same pixel costs nothing — that is what
    // keeps a stopped transport at zero repaints.
    const int previousX = hasPlayheadX_ ? playheadLineX_ : x;
    if (hasPlayheadX_ && x == playheadLineX_)
        return;
    hasPlayheadX_ = true;
    playheadLineX_ = x;

    const auto strip = playheadStripFor(previousX).getUnion(playheadStripFor(x)).getIntersection(gridRegion());
    if (!strip.isEmpty())
        requestRepaintStrip(strip);
}

//==============================================================================
void PianoRollComponent::resized() {
    // THE one carve-up. Vertically the roll is three bands, top to bottom:
    //
    //   1. the CHIP TOOLBAR      (kToolbarHeight)   — this component's own chrome
    //   2. the RULER band        (rulerBandHeight_) — left blank for the panel's ruler, a SIBLING
    //                                                 drawn on top of it (see setRulerBandHeight)
    //   3. the NOTE CANVAS       (the remainder)    — keys column gutter + grid
    //   4. the VELOCITY STRIP    (velocityLaneHeightPx(), 0 while hidden) — carved from the BOTTOM
    //                                                 first, full width, so the scale panel, the
    //                                                 keys column and the grid all stop above it
    //
    // Band 2 is why the toolbar ends up ABOVE the ruler instead of sandwiched between the ruler and
    // the notes: the roll's rect spans the whole unit and simply does not paint that strip.
    // rulerBandHeight_ is 0 by default, which collapses this to the original toolbar-then-canvas
    // layout for a bare roll. Adding another context toolbar later is one more removeFromTop HERE and
    // a second constant — no y-coordinate anywhere else in the file changes, because everything below
    // reads canvasTop().
    auto bounds = getLocalBounds();
    auto header = bounds.removeFromTop(kToolbarHeight);
    bounds.removeFromTop(rulerBandHeight_);
    // A clip with two views takes the drum view's Clips chip, whole or triangle only, so a view switch moves nothing.
    backButtonBounds_ = drumKitTrack_ && !drumBackChip_.isEmpty() ? drumBackChip_ : clipsBackChipBounds(kToolbarHeight);
    header.removeFromLeft(backButtonBounds_.getRight() + 7 - header.getX());
    // The view switch sits where the drum view has it. A header too narrow for what follows moves it left, towards
    // Clips, before any control is clipped.
    constexpr int kQuantiseAndScaleWidth = 24 + 2 + 24 + 2 + 24 + 2 + 50 + 2 + 72 + 4 + 50 + 2 + 24; // the carve below
    constexpr int kHearNotesWidth = 24;
    constexpr int kPlayClipWidth = 72; // the drum toolbar's Play clip slot
    const int fullRest =
        kPlayClipWidth + 4 + kHearNotesWidth + 4 + 4 + kQuantiseAndScaleWidth + 4 + velocityGroupWidth(*this);
    // A narrow header keeps every control: Play clip shrinks to its icon and "Set" gives up its caption.
    const int switchWidth = drumKitTrack_ && !viewSwitchSlot_.isEmpty() ? viewSwitchSlot_.getWidth() + 4 : 0;
    const bool compact = header.getWidth() - switchWidth < fullRest;
    const int playWidth = compact ? kHearNotesWidth : kPlayClipWidth;
    const int rest = fullRest - (kPlayClipWidth - playWidth) - (compact ? velocityCaptionSlot(*this) : 0);
    juce::Rectangle<int> viewSwitchBounds;
    if (drumKitTrack_ && !viewSwitchSlot_.isEmpty()) {
        const int x = std::min(viewSwitchSlot_.getX(), header.getRight() - viewSwitchSlot_.getWidth() - rest);
        // A compact drum header has no name, so its switch starts left of where the name would: follow it there.
        viewSwitchBounds = viewSwitchSlot_.withX(std::max(std::min(header.getX(), viewSwitchSlot_.getX()), x));
        header.removeFromLeft(viewSwitchBounds.getRight() + 4 - header.getX());
    } else {
        // No switch for the name to sit before: it takes a fixed slot, which a narrow header gives up.
        header.removeFromLeft(juce::jlimit(0, 124, header.getWidth() - rest));
    }
    viewSwitch_->setBounds(viewSwitchBounds);
    clipLoop_->button().setBounds(header.removeFromLeft(playWidth).reduced(0, 2));
    header.removeFromLeft(4);
    hearNotes_->button().setBounds(header.removeFromLeft(kHearNotesWidth).reduced(2, 2));
    header.removeFromLeft(4);
    // Six chips. The GAPS carry meaning: 4 px separates groups, 2 px separates members of one
    // group, so "the three quantise verbs" (position, length, pitch — the order the feature was
    // designed in) read as one cluster and "scale + its row filter" as another. Every glyph chip is
    // the same 24 px so the row reads as a toolbar rather than a ransom note.
    quantiseButtonBounds_ = header.removeFromLeft(24).reduced(2, 2);
    header.removeFromLeft(2);
    quantiseLengthButtonBounds_ = header.removeFromLeft(24).reduced(2, 2);
    header.removeFromLeft(2);
    quantisePitchButtonBounds_ = header.removeFromLeft(24).reduced(2, 2);
    header.removeFromLeft(2);
    grooveButtonBounds_ = header.removeFromLeft(50).reduced(2, 2);
    header.removeFromLeft(2);
    functionsButtonBounds_ = header.removeFromLeft(72).reduced(2, 2);
    header.removeFromLeft(4);
    scaleButtonBounds_ = header.removeFromLeft(50).reduced(2, 2);
    header.removeFromLeft(2);
    scaleFilterButtonBounds_ = header.removeFromLeft(24).reduced(2, 2);
    // The Velocity + Humanize chips (next along), the value box (the header's right end) and the
    // velocity strip (the canvas's bottom band) — see PianoRollVelocity.cpp.
    layoutVelocityControls(header, bounds, !compact);

    // The panel sits WEST of the keys column, below the toolbar and ruler rows (its own controls, not
    // the toolbar's chips, are how the user works it) — carved BEFORE the keys column, at its
    // CURRENT animated width (see leftGutterWidth()), so leftGutterWidth() and this layout can
    // never disagree about where the grid starts, at any point in the slide.
    const int scaleWidth = leftGutterWidth() - kKeysColumnWidth;
    if (scaleWidth > 0)
        scalePanel_.setBounds(bounds.removeFromLeft(scaleWidth));
    else
        scalePanel_.setBounds({});

    keysColumnBounds_ = bounds.removeFromLeft(kKeysColumnWidth);
    noteGridBounds_ = bounds; // a REAL gutter: beatToX(firstVisibleBeat) == this rect's left edge
    layoutHeaderChips();
}

//==============================================================================
// ---- Simple accessors (moved out of the header — see PianoRollComponent.h for each contract) ----
double PianoRollComponent::getPlayheadBeat() const noexcept { return playheadBeat_; }

juce::Rectangle<int> PianoRollComponent::getBackButtonBounds() const noexcept { return backButtonBounds_; }
juce::Rectangle<int> PianoRollComponent::getQuantiseButtonBounds() const noexcept { return quantiseButtonBounds_; }
juce::Rectangle<int> PianoRollComponent::getQuantiseLengthButtonBounds() const noexcept {
    return quantiseLengthButtonBounds_;
}
juce::Rectangle<int> PianoRollComponent::getQuantisePitchButtonBounds() const noexcept {
    return quantisePitchButtonBounds_;
}
juce::Rectangle<int> PianoRollComponent::getScaleFilterButtonBounds() const noexcept {
    return scaleFilterButtonBounds_;
}
juce::Rectangle<int> PianoRollComponent::getKeysColumnBounds() const noexcept { return keysColumnBounds_; }
juce::Rectangle<int> PianoRollComponent::getNoteGridBounds() const noexcept { return noteGridBounds_; }

PianoRollComponent::HeaderButtonId PianoRollComponent::getHoveredHeaderButtonForTest() const noexcept {
    return hoveredHeaderButton_;
}
bool PianoRollComponent::isHeaderButtonHoveredForTest(HeaderButtonId which) const noexcept {
    return hoveredHeaderButton_ == which;
}

int PianoRollComponent::blackKeyWidthPx(int columnWidth) noexcept {
    return (int)std::llround((double)columnWidth * (double)kBlackKeyWidthFraction);
}
int PianoRollComponent::blackKeyInsetForTest() const noexcept { return blackKeyWidthPx(keysColumnBounds_.getWidth()); }

juce::Colour PianoRollComponent::labelColourFor(juce::Colour keyFill) noexcept { return keyFill.contrasting(0.7f); }

bool PianoRollComponent::isQuantiseFlashingForTest() const noexcept { return quantiseFlash_; }

} // namespace synth::ui
