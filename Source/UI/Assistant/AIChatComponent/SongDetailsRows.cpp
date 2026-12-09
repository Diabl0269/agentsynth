#include "SongDetailsRows.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/IconGlyphs.h"
#include "UI/Theme/ReadableText.h"
#include "UI/Theme/Theme.h"
#include "UI/Timeline/TrackColour.h"

namespace synth {

// Concern: the rows of a built song's Details fold (see SongDetailsRows.h).

namespace {

constexpr float kPanelRadius = 4.0f;

juce::AttributedString makeText() {
    juce::AttributedString text;
    text.setJustification(juce::Justification::topLeft);
    text.setWordWrap(juce::AttributedString::byWord);
    return text;
}

} // namespace

SongDetailsRows::SongDetailsRows() {
    setComponentID("songDetailsRows");
    setTitle("Song details");
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    addChildComponent(showClip_);
    showClip_.setComponentID("songCardShowMelodyClip");
    showClip_.setTitle("Show your melody clip");
    showClip_.setTooltip("Scroll the timeline to your melody's clip and highlight it");
    showClip_.onClick = [this] {
        if (onShowClip)
            onShowClip();
    };
}

void SongDetailsRows::setDetails(const songsteps::SongDetails& details, bool clipInProject,
                                 SongTrackDots::ColourLookup trackColour) {
    details_ = details;
    clipInProject_ = clipInProject && details.builtAroundMelody();
    trackColour_ = std::move(trackColour);
    rows_.clear();
    if (details.request.isNotEmpty())
        rows_.push_back({Kind::request, {}, -1, false});
    if (details.builtAroundMelody())
        rows_.push_back({Kind::melody, {}, -1, false});
    for (size_t i = 0; i < details.tracks.size(); ++i)
        rows_.push_back({Kind::part, details.tracks[i].name, (int)i, details.tracks[i].playsMelody});
    for (const auto& line : details.notes)
        rows_.push_back({Kind::note, line, -1, false});
    if (rows_.empty())
        rows_.push_back({Kind::note, "No further details for this song.", -1, false});
    plain_ = details.isEmpty() ? juce::String("No further details for this song.") : details.plainText(clipInProject_);
    setDescription(plain_);
    showClip_.setVisible(clipInProject_);
    resized();
    repaint();
}

juce::Colour SongDetailsRows::colourOfPart(int partIndex) const {
    if (trackColour_)
        if (const auto colour = trackColour_(details_.tracks[(size_t)partIndex].name))
            return *colour;
    if (!trackColour_)
        return synth::ui::trackPaletteColour(partIndex);
    return synth::theme::themeOf(*this).colors.textMuted; // the track is no longer in the project
}

// The name is drawn in the track's colour, pushed toward black or white until it reads on the panel (a pale track
// colour would vanish on a light theme).
juce::Colour SongDetailsRows::partTextColour(int partIndex) const {
    const auto& c = synth::theme::themeOf(*this).colors;
    const auto panel = c.surface.overlaidWith(c.bg0.withAlpha(0.6f));
    return synth::ui::readableOn(colourOfPart(partIndex), panel, (float)synth::theme::kReadableTextContrast);
}

int SongDetailsRows::melodyPartIndex() const {
    for (size_t i = 0; i < details_.tracks.size(); ++i)
        if (details_.tracks[i].name == details_.melodyTrack)
            return (int)i;
    return -1;
}

juce::Colour SongDetailsRows::partColour(const juce::String& name) const {
    for (const auto& row : rows_)
        if (row.kind == Kind::part && row.name == name)
            return colourOfPart(row.partIndex);
    return juce::Colours::transparentBlack;
}

int SongDetailsRows::partRowCount() const {
    int count = 0;
    for (const auto& row : rows_)
        count += row.kind == Kind::part ? 1 : 0;
    return count;
}

// One geometry for height, bounds and paint: each row's wrapped text, where it starts and how tall it is.
std::vector<SongDetailsRows::Placed> SongDetailsRows::place(int width, bool withColours) const {
    const auto& c = synth::theme::themeOf(*this).colors;
    const juce::Font font{juce::FontOptions(kFontSize)};
    const auto bold = font.boldened();
    const int full = juce::jmax(40, width - 2 * kPadX);
    std::vector<Placed> placed;
    int y = kPadY;
    const auto colourOr = [&](juce::Colour wanted) { return withColours ? wanted : juce::Colours::white; };
    for (const auto& row : rows_) {
        Placed p;
        auto text = makeText();
        int textWidth = full;
        switch (row.kind) {
        case Kind::request:
            text.append("You asked  ", font, colourOr(c.textMuted));
            text.append(details_.request, font, colourOr(c.textPrimary));
            break;
        case Kind::melody: {
            p.textX = kGlyphSide + 6;
            textWidth = full - p.textX;
            const auto line = details_.melodyLine(clipInProject_);
            if (clipInProject_) {
                const auto head = line.upToLastOccurrenceOf(" plays on ", true, false);
                text.append(head, font, colourOr(c.textPrimary));
                const int part = melodyPartIndex();
                text.append(juce::String::fromUTF8("\xE2\x97\x8F "), font,
                            colourOr(part >= 0 ? colourOfPart(part) : c.textMuted));
                text.append(details_.melodyTrack, bold, colourOr(part >= 0 ? partTextColour(part) : c.textPrimary));
            } else {
                text.append(line, font, colourOr(c.textPrimary));
            }
            p.hasButton = clipInProject_;
            break;
        }
        case Kind::part: {
            const auto& track = details_.tracks[(size_t)row.partIndex];
            p.textX = kDotSize + 8;
            textWidth = full - p.textX - (row.playsMelody ? kGlyphSide + 6 : 0);
            text.append(track.name, bold, colourOr(partTextColour(row.partIndex)));
            text.append("  " + track.rest, font, colourOr(c.textMuted));
            break;
        }
        case Kind::note:
            text.append(row.name, font, colourOr(c.textMuted));
            break;
        }
        p.text.createLayout(text, (float)juce::jmax(20, textWidth));
        const int textHeight =
            juce::jmax(juce::roundToInt(font.getHeight() * 1.25f), (int)std::ceil(p.text.getHeight()));
        p.y = y;
        p.height = textHeight;
        if (p.hasButton) {
            p.buttonY = y + textHeight + 3;
            p.height = textHeight + 3 + synth::ui::kTextLinkPillHeight;
        }
        y += p.height + kRowGap;
        placed.push_back(std::move(p));
    }
    return placed;
}

int SongDetailsRows::heightFor(int width) const {
    const auto placed = place(width, false);
    if (placed.empty())
        return 2 * kPadY;
    return placed.back().y + placed.back().height + kPadY;
}

void SongDetailsRows::resized() {
    if (!clipInProject_)
        return;
    const auto placed = place(getWidth(), false);
    for (size_t i = 0; i < placed.size(); ++i)
        if (placed[i].hasButton) {
            const int width = showClip_.getIdealWidth() + 2 * synth::ui::kTextLinkPillPadX;
            showClip_.setBounds(kPadX + placed[i].textX, placed[i].buttonY, width, synth::ui::kTextLinkPillHeight);
        }
}

void SongDetailsRows::paint(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(c.bg0.withAlpha(0.6f));
    g.fillRoundedRectangle(bounds, kPanelRadius);
    g.setColour(c.border);
    g.drawRoundedRectangle(bounds.reduced(0.5f), kPanelRadius, 1.0f);

    const auto placed = place(getWidth(), true);
    const juce::Font font{juce::FontOptions(kFontSize)};
    const int firstLine = juce::roundToInt(font.getHeight() * 1.25f);
    for (size_t i = 0; i < placed.size() && i < rows_.size(); ++i) {
        const auto& p = placed[i];
        const auto& row = rows_[i];
        const float lineMid = (float)p.y + (float)firstLine / 2.0f;
        p.text.draw(g, juce::Rectangle<float>((float)(kPadX + p.textX), (float)p.y,
                                              (float)(getWidth() - 2 * kPadX - p.textX), (float)p.height));
        if (row.kind == Kind::melody) {
            const juce::Rectangle<float> glyph((float)kGlyphSide, (float)kGlyphSide);
            synth::theme::paintGlyph(g, synth::theme::Glyph::Note,
                                     glyph.withCentre({(float)kPadX + kGlyphSide / 2.0f, lineMid}), c.accent);
        } else if (row.kind == Kind::part) {
            g.setColour(colourOfPart(row.partIndex));
            g.fillEllipse(juce::Rectangle<float>((float)kDotSize, (float)kDotSize)
                              .withCentre({(float)kPadX + kDotSize / 2.0f, lineMid}));
            if (row.playsMelody)
                synth::theme::paintGlyph(g, synth::theme::Glyph::Note,
                                         juce::Rectangle<float>((float)kGlyphSide, (float)kGlyphSide)
                                             .withCentre({(float)(getWidth() - kPadX) - kGlyphSide / 2.0f, lineMid}),
                                         c.accent);
        }
    }
}

void SongDetailsRows::paintOverChildren(juce::Graphics& g) {
    if (hasKeyboardFocus(false))
        synth::ui::paintFocusRing(g, getLocalBounds().toFloat(), *this, kPanelRadius);
}

bool SongDetailsRows::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0)) {
        copyAll();
        return true;
    }
    return false;
}

void SongDetailsRows::mouseUp(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu())
        return;
    juce::PopupMenu menu;
    menu.addItem("Copy details", [safe = juce::Component::SafePointer<SongDetailsRows>(this)] {
        if (safe != nullptr)
            safe->copyAll();
    });
    menu.showMenuAsync(synth::ui::contextMenuOptionsAtPointer());
}

void SongDetailsRows::copyAll() const {
    if (copySink_)
        copySink_(plain_);
    else
        juce::SystemClipboard::copyTextToClipboard(plain_);
}

} // namespace synth
