#pragma once

// The picker's metrics, colours and its one row component. Included by ModMatrixPicker.cpp only.

#include "ModMatrixPicker.h"
#include "ModMatrixPickerRowAction.h"
#include "UI/Graph/FamilyIcon.h"
#include "UI/Layout/SearchMatch.h"
#include "UI/Layout/SwitchGlide.h"
#include "UI/Layout/TagHue.h"
#include "UI/Layout/TextFit.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kWidth = 300;
constexpr int kMaxHeight = 360;
constexpr int kOuterPadding = 6;
constexpr int kSearchHeight = 26;
constexpr int kRowHeight = 24;
constexpr int kHeaderHeight = 20;
constexpr int kDetailRowHeight = 40; // a row with a second line
constexpr float kDetailFontSize = 11.0f;
constexpr float kRowFontSize = 13.0f;
constexpr float kHeaderFontSize = 11.0f;
constexpr int kSearchGap = 8;      // between the search field and the list
constexpr int kHighlightInset = 2; // the selection highlight's inset from the row's left edge
constexpr int kMarkGap = 8;        // highlight edge to the tick or plus, and the same again from it to the name
constexpr int kMarkSize = 8;       // a tick or plus is this wide
constexpr int kGlyphGutter = kMarkSize + kMarkGap; // mark and the gap after it, before the text of a gutter row
constexpr int kOverscan = 4 * kRowHeight; // rows kept past each edge of the view, so a scroll never shows a gap
constexpr int kActionSize = 20;           // a row's action button, square
constexpr float kHintFontSize = 11.0f;
constexpr int kFamilyIconSize = 14;
constexpr int kFamilyIconGap = 6;

struct Palette {
    juce::Colour panel = juce::Colours::darkgrey.darker(0.4f);
    juce::Colour border = juce::Colours::grey.darker();
    juce::Colour field = juce::Colours::black.withAlpha(0.35f);
    juce::Colour text = juce::Colours::white;
    juce::Colour muted = juce::Colours::grey;
    juce::Colour accent = juce::Colours::lightblue;
    juce::Colour success = juce::Colours::limegreen;
    synth::theme::Colors colors; // for the tag hues
    float radius = 6.0f;
};

// Theme tokens when the themed LookAndFeel is active, plain colours otherwise (headless tests, or a
// parentless CallOutBox window).
Palette paletteFor(juce::Component& comp) {
    Palette p;
    if (dynamic_cast<synth::theme::AppLookAndFeel*>(&comp.getLookAndFeel()) != nullptr) {
        const auto& theme = synth::theme::themeOf(comp);
        const auto& c = theme.colors;
        p.panel = c.surface;
        p.border = c.border;
        p.field = c.bg0;
        p.text = c.textPrimary;
        p.muted = c.textMuted;
        p.accent = c.accent;
        p.success = c.success;
        p.colors = c;
        p.radius = theme.metrics.cornerRadius;
    }
    return p;
}

} // namespace

// One header or item line in view: a recycled component bound to an entry of the list. It keeps the fade the filter
// steers, and reports a click and its own hover by entry so the picker keeps the highlight.
class ModMatrixPicker::Row
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    explicit Row(ModMatrixPicker& owner)
        : owner_(owner) {
        fade.onFrame = [this] { owner_.onRowFadeFrame(); };
        getProperties().set("stackedListRow", true); // rows stack edge to edge; the layout sweep knows the mark
        actionButton_.setComponentID("rowAction");
        addChildComponent(actionButton_);
        actionButton_.onPress = [this] {
            if (entry_ >= 0 && !header_)
                owner_.pressAction(entry_);
        };
    }

    RowActionButton* actionButton() noexcept { return actionButton_.isVisible() ? &actionButton_ : nullptr; }

    FadeVisibility fade{this};

    int entry() const noexcept { return entry_; }
    float switchAmount() const noexcept { return switchGlide_.amount(); }
    float tickAmount() const noexcept { return tickGlide_.amount(); }
    float dimAmount() const noexcept { return dimGlide_.amount(); }
    bool isDimmed() const noexcept { return dimmed_; }
    // The row turned muted or plain while the list stayed open (a step undone or redone): its text fades across.
    void glideDim() {
        dimGlide_.retarget(!dimmed_, false);
        dimGlide_.retarget(dimmed_, true);
    }
    int itemId() const noexcept { return header_ ? -1 : itemId_; }
    // The tick moved onto or off this row while the list stayed open: it fades from where it was.
    void glideTick() {
        tickGlide_.retarget(!ticked_, false);
        tickGlide_.retarget(ticked_, true);
    }
    void unbind() noexcept { entry_ = -1; }
    void bindHeader(int entry, const juce::String& text) {
        entry_ = entry;
        header_ = true;
        text_ = text;
        detail_ = {};
        tag_ = {};
        isCurrent_ = ticked_ = isNew_ = gutter_ = backRow_ = warning_ = false;
        familyIcon_.set(std::nullopt);
        hint_ = {};
        switchOn_.reset();
        actionButton_.setVisible(false);
        setTitle(text);
        spoken_ = {};
        setTooltip({});
        setEnabled(true);
        setInterceptsMouseClicks(false, false);
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
    // A disabled row is announced as unavailable and takes no pick; its detail says why.
    void bindItem(int entry, const Item& item, bool isCurrent, bool gutter) {
        // The switch glides only when this very entry stays bound; any other bind lands at once.
        const bool sameEntry = entry_ == entry && !header_ && itemId_ == item.id && switchOn_.has_value();
        itemId_ = item.id;
        entry_ = entry;
        header_ = false;
        text_ = item.text;
        detail_ = item.detail;
        isCurrent_ = isCurrent;
        backRow_ = item.backRow;
        warning_ = item.warning;
        familyIcon_.set(item.familyIcon);
        ticked_ = item.ticked;
        tickGlide_.retarget(ticked_, false);
        dimmed_ = item.dimmed;
        dimGlide_.retarget(dimmed_, false);
        isNew_ = item.isNew;
        tag_ = item.tag;
        hint_ = item.hint;
        switchOn_ = item.switchOn;
        if (switchOn_)
            switchGlide_.retarget(*switchOn_, sameEntry);
        gutter_ = gutter;
        actionButton_.setVisible(item.action.has_value());
        if (item.action)
            actionButton_.bind(*item.action);
        const auto spoken = detail_.isNotEmpty() ? text_ + ", " + detail_ : text_;
        const auto tagged = tag_.isNotEmpty() ? spoken + ", " + tag_ : spoken;
        const auto announced = switchOn_ ? tagged + (*switchOn_ ? ", on" : ", off") : tagged;
        setTitle(item.accessibleName.isNotEmpty() ? item.accessibleName : announced);
        spoken_ = spoken;
        fitTooltip();
        setEnabled(item.enabled);
        setInterceptsMouseClicks(true, true);
        setMouseCursor(item.enabled ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    void setHighlighted(bool on) {
        if (highlighted_ != on) {
            highlighted_ = on;
            repaint();
        }
    }
    void setActionSelected(bool on) { actionButton_.setSelected(on); }
    void setPalette(const Palette& p) {
        palette_ = p;
        actionButton_.setColours(p.muted, p.accent);
        repaint();
    }
    void lookAndFeelChanged() override { familyIcon_.themeChanged(); }
    void resized() override {
        auto content = getLocalBounds().reduced(12, 0);
        actionButton_.setBounds(content.removeFromRight(kActionSize).withSizeKeepingCentre(kActionSize, kActionSize));
        fitTooltip();
    }
    // The (trimmed) search query whose matched letters this row paints highlighted.
    void setQuery(const juce::String& query) {
        if (query_ != query) {
            query_ = query;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override {
        auto bounds = getLocalBounds();
        if (header_) {
            g.setColour(palette_.muted);
            g.setFont(juce::Font(juce::FontOptions(kHeaderFontSize, juce::Font::bold)));
            g.drawText(text_, bounds.reduced(6, 0), juce::Justification::centredLeft, true);
            return;
        }
        if (highlighted_) {
            g.setColour(palette_.accent.withAlpha(0.25f));
            g.fillRoundedRectangle(bounds.toFloat().reduced((float)kHighlightInset, 1.0f), 3.0f);
        }
        // The row a combo currently holds is set apart by colour and weight, not by a glyph.
        const auto plain = warning_ ? palette_.colors.warning : isCurrent_ ? palette_.accent : palette_.text;
        const auto textColour =
            !isEnabled() ? palette_.muted : plain.interpolatedWith(palette_.muted, dimGlide_.amount());
        const auto font = rowFont();
        const auto fill = palette_.accent.withAlpha(0.28f);
        auto content = contentArea();
        if (gutter_)
            paintMark(g, content.removeFromLeft(kGlyphGutter));
        if (familyIcon_.isSet()) {
            familyIcon_.paint(g, *this, content.removeFromLeft(kFamilyIconSize).toFloat());
            content.removeFromLeft(kFamilyIconGap);
        }
        if (actionButton_.isVisible())
            content.removeFromRight(kActionSize + 6);
        if (isNew_)
            paintTag(g, content, "New");
        else if (tag_.isNotEmpty())
            paintTag(g, content, tag_);
        if (switchOn_) // before its tag: the accent pill with the knob right when on, an outline when off
            switchGlide_.paint(g, SwitchGlide::takeFromRight(content).toFloat(),
                               {palette_.accent, palette_.muted, palette_.panel});
        if (hint_.isNotEmpty())
            paintHint(g, content);
        if (detail_.isEmpty()) {
            drawSearchHighlightedText(g, text_, query_, content, font, textColour, fill, palette_.accent);
            return;
        }
        auto lines = content.withTrimmedTop(3).withTrimmedBottom(3);
        drawSearchHighlightedText(g, text_, query_, lines.removeFromTop(lines.getHeight() / 2), font, textColour, fill,
                                  palette_.accent);
        drawSearchHighlightedText(g, detail_, query_, lines, juce::Font(juce::FontOptions(kDetailFontSize)),
                                  palette_.muted, fill, palette_.accent);
    }

    // Where the row's lines start and end: a gutter row starts its mark kMarkGap in from the highlight's left edge.
    juce::Rectangle<int> contentArea() const {
        auto content = getLocalBounds().reduced(12, 0);
        if (gutter_)
            content.setLeft(kHighlightInset + kMarkGap);
        return content;
    }

    // The tick of the current item, or the green plus of a row that creates, in the first kMarkSize of its gutter.
    void paintMark(juce::Graphics& g, juce::Rectangle<int> gutter) const {
        const auto centre = gutter.removeFromLeft(kMarkSize).toFloat().getCentre();
        if (backRow_) {
            juce::Path chevron;
            chevron.startNewSubPath(centre.x + 2.5f, centre.y - 4.5f);
            chevron.lineTo(centre.x - 2.5f, centre.y);
            chevron.lineTo(centre.x + 2.5f, centre.y + 4.5f);
            g.setColour(palette_.accent);
            g.strokePath(chevron,
                         juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        } else if (isNew_) {
            g.setColour(palette_.success);
            g.drawLine(centre.x - 4.0f, centre.y, centre.x + 4.0f, centre.y, 1.6f);
            g.drawLine(centre.x, centre.y - 4.0f, centre.x, centre.y + 4.0f, 1.6f);
        } else if (tickGlide_.amount() > 0.0f) {
            juce::Path tick;
            tick.startNewSubPath(centre.x - 4.0f, centre.y);
            tick.lineTo(centre.x - 1.5f, centre.y + 3.0f);
            tick.lineTo(centre.x + 4.0f, centre.y - 3.5f);
            g.setColour((isEnabled() ? palette_.accent : palette_.muted).withMultipliedAlpha(tickGlide_.amount()));
            g.strokePath(tick, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // The width left for the text lines once the gutter, action button, tag, switch and hint have taken theirs: the
    // same takes paint() makes, in the same order.
    juce::Rectangle<int> textArea() const {
        auto content = contentArea();
        if (gutter_)
            content.removeFromLeft(kGlyphGutter);
        if (familyIcon_.isSet())
            content.removeFromLeft(kFamilyIconSize + kFamilyIconGap);
        if (actionButton_.isVisible())
            content.removeFromRight(kActionSize + 6);
        if (isNew_ || tag_.isNotEmpty())
            content.removeFromRight(tagWidth(isNew_ ? juce::String("New") : tag_) + 6);
        if (switchOn_)
            SwitchGlide::takeFromRight(content);
        if (hint_.isNotEmpty())
            content.removeFromRight(hintWidth(content) + 8);
        return content;
    }

    // The hover words ("Name, detail") show only while a line of the row is cut off: a tooltip that repeats what is
    // already on screen is noise. Runs on a bind and on every resize, since a scrollbar or a resize moves the cut.
    void fitTooltip() {
        const int width = textArea().getWidth();
        const bool cut =
            !header_ && spoken_.isNotEmpty() &&
            (textIsCut(rowFont(), text_, width) ||
             (detail_.isNotEmpty() && textIsCut(juce::Font(juce::FontOptions(kDetailFontSize)), detail_, width)));
        setTooltip(cut ? spoken_ : juce::String());
    }

    juce::Font rowFont() const {
        return juce::Font(
            juce::FontOptions(kRowFontSize, isCurrent_ || backRow_ ? juce::Font::bold : juce::Font::plain));
    }

    // A tag ("New", or the row's kind word) at the row's right edge, which takes that width off `content`.
    void paintTag(juce::Graphics& g, juce::Rectangle<int>& content, const juce::String& label) const {
        const auto box = content.removeFromRight(tagWidth(label)).withSizeKeepingCentre(tagWidth(label), kTagHeight);
        content.removeFromRight(6);
        drawTag(g, box.toFloat(), label, palette_.colors);
    }

    int hintWidth(const juce::Rectangle<int>& content) const {
        const juce::Font font{juce::FontOptions(kHintFontSize)};
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(font, hint_, 0.0f, 0.0f);
        return juce::jmin((int)std::ceil(glyphs.getBoundingBox(0, -1, true).getWidth()) + 2, content.getWidth() / 2);
    }

    // A muted note (an action's key) right-aligned before the tag; it never squeezes the row's own text below half.
    void paintHint(juce::Graphics& g, juce::Rectangle<int>& content) const {
        g.setColour(palette_.muted);
        g.setFont(juce::Font{juce::FontOptions(kHintFontSize)});
        g.drawText(hint_, content.removeFromRight(hintWidth(content)), juce::Justification::centredRight, true);
        content.removeFromRight(8);
    }

    void mouseEnter(const juce::MouseEvent&) override {
        if (entry_ >= 0 && !header_)
            owner_.hoverEntry(entry_);
    }
    void mouseMove(const juce::MouseEvent&) override {
        if (entry_ >= 0 && !header_ && !highlighted_)
            owner_.hoverEntry(entry_);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { // a right-click asks for the row's menu and never picks it
            if (entry_ >= 0 && !header_)
                owner_.requestRowMenu(entry_, std::nullopt);
            return;
        }
        if (entry_ >= 0 && !header_ && isEnabled() && getLocalBounds().contains(e.getPosition()))
            owner_.chooseEntry(entry_);
    }

private:
    ModMatrixPicker& owner_;
    int entry_ = -1;
    bool header_ = false;
    juce::String text_;
    juce::String detail_;
    juce::String tag_;
    juce::String hint_;
    juce::String spoken_; // the name and detail the tooltip says while a line is cut
    juce::String query_;
    std::optional<bool> switchOn_;
    int itemId_ = -1;
    SwitchGlide switchGlide_{*this};
    SwitchGlide tickGlide_{*this}; // used only for its eased 0..1: the tick's opacity
    SwitchGlide dimGlide_{*this};  // likewise: how far the text has faded to the muted colour
    bool dimmed_ = false;
    RowActionButton actionButton_;
    bool isCurrent_ = false;
    bool ticked_ = false;
    bool isNew_ = false;
    bool gutter_ = false;
    Palette palette_;
    bool backRow_ = false;
    bool warning_ = false;
    FamilyIcon familyIcon_;
    bool highlighted_ = false;
};

} // namespace synth::ui
