#pragma once

// The small parts of the Add source list: a source row, a group's fold header and the "Expand all" links.
// Each is a real Tab stop with the accent focus ring (radius 6), a screen-reader name and a tooltip.
// Up/Down are left to the page, which walks them as one list.

#include "ModDotGlyphButton.h"
#include "ModDotMotion.h"
#include "ModDotPalette.h"
#include "ModSourceCatalog.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/SearchMatch.h"
#include "UI/Theme/ControlEdge.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace synth::ui {

/** One source in a group, with how many things it already moves on the right ("2 targets", "Not used yet"). An
 *  "added" source (already on the knob) is greyed and cannot be picked twice. A "New <module>" row (`newType` set)
 *  carries a small "New" tag instead and creates that module when picked. */
class ModDotChoiceRow final
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kHeight = 26;
    static constexpr int kUsageWidth = 86;

    ModDotChoiceRow(ModSourceItem item, bool added, juce::String usage = {}, juce::String newType = {})
        : item_(std::move(item))
        , added_(added)
        , usage_(std::move(usage))
        , newType_(std::move(newType))
        , hover_(*this) {
        setWantsKeyboardFocus(true);
        auto title = item_.label();
        if (isNew()) {
            setTitle(title + ", new module");
            setTooltip("Create " + title + " and add it as a source");
        } else {
            setTitle(title + (usage_.isNotEmpty() ? ", " + usage_ : juce::String()) + (added ? ", added" : ""));
            setTooltip(added ? title + " is already on this knob" : "Add " + title);
        }
        setMouseCursor(added ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    }

    bool isNew() const noexcept { return newType_.isNotEmpty(); }
    /** The factory key a "New" row creates; empty for an existing source. */
    const juce::String& newType() const noexcept { return newType_; }
    const juce::String& usageText() const noexcept { return usage_; }
    /** What a search matches: the module's key and aliases for a "New" row (so "adsr" and "amp env" find "New Env"),
     *  else the label and aliases. */
    juce::String matchText() const {
        return isNew() ? (item_.aliases.isEmpty() ? newType_ : newType_ + " " + item_.aliases) : item_.searchText();
    }

    const ModSourceItem& item() const noexcept { return item_; }
    bool isAdded() const noexcept { return added_; }
    void setQuery(const juce::String& query) {
        if (query != query_) {
            query_ = query;
            repaint();
        }
    }
    const juce::String& query() const noexcept { return query_; }

    std::function<void(const ModDotChoiceRow&)> onPick;
    /** The pointer is over the row or it has keyboard focus (true), or neither any more (false): the port panel
     *  previews the cable the row would make. */
    std::function<void(const ModDotChoiceRow&, bool lit)> onHighlight;

    /** Picks it, as a click or Return would; an added source does nothing. */
    void pick() {
        if (!added_ && onPick)
            onPick(*this);
    }

    void paint(juce::Graphics& g) override {
        const auto p = modDotPaletteFor(*this);
        const auto area = juce::Rectangle<float>(0.0f, 0.0f, (float)getWidth(), (float)kHeight).reduced(4.0f, 1.0f);
        if (!added_ && hover_.value() > 0.0f) {
            g.setColour(p.hover.withAlpha(hover_.value()));
            g.fillRoundedRectangle(area, 6.0f);
        }
        const auto text = juce::Rectangle<int>(0, 0, getWidth(), kHeight).reduced(14, 0);
        auto labelArea = text;
        if (isNew())
            paintNewTag(g, p, labelArea.removeFromRight(36));
        else if (usage_.isNotEmpty()) {
            g.setColour(added_ ? p.disabled : p.muted);
            g.setFont(juce::Font(juce::FontOptions(11.0f)));
            g.drawText(usage_, labelArea.removeFromRight(kUsageWidth), juce::Justification::centredRight);
        }
        drawSearchHighlightedText(g, item_.label(), query_, labelArea, juce::Font(juce::FontOptions(12.5f)),
                                  added_ ? p.disabled : p.text, p.accent.withAlpha(0.28f), p.accent);
        paintFocusRing(g, area, *this, 6.0f);
    }
    void mouseEnter(const juce::MouseEvent&) override {
        hover_.setHovered(true);
        hovered_ = true;
        notifyHighlight();
    }
    void mouseExit(const juce::MouseEvent&) override {
        hover_.setHovered(false);
        hovered_ = false;
        notifyHighlight();
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (getLocalBounds().contains(e.getPosition()))
            pick();
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if (key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey) {
            pick();
            return true;
        }
        return false;
    }
    void focusGained(FocusChangeType) override {
        focused_ = true;
        repaint();
        notifyHighlight();
    }
    void focusLost(FocusChangeType) override {
        focused_ = false;
        repaint();
        notifyHighlight();
    }

private:
    void notifyHighlight() {
        const bool lit = hovered_ || focused_;
        if (lit != lit_ && onHighlight) {
            lit_ = lit;
            onHighlight(*this, lit);
        }
    }

    static void paintNewTag(juce::Graphics& g, const ModDotPalette& p, juce::Rectangle<int> area) {
        const auto pill = area.toFloat().withSizeKeepingCentre((float)area.getWidth(), 14.0f);
        g.setColour(p.accent.withAlpha(0.18f));
        g.fillRoundedRectangle(pill, 7.0f);
        g.setColour(p.accent);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText("New", pill.toNearestInt(), juce::Justification::centred);
    }

    ModSourceItem item_;
    bool added_;
    juce::String usage_;
    juce::String newType_;
    juce::String query_;
    ModDotHoverFade hover_;
    bool hovered_ = false;
    bool focused_ = false;
    bool lit_ = false;
};

/** A group's header: fold arrow, name, count. Click, Return or Space toggles; Left folds, Right unfolds. */
class ModDotGroupHeader final : public juce::Button {
public:
    static constexpr int kHeight = 26;

    explicit ModDotGroupHeader(juce::String groupName)
        : juce::Button(groupName)
        , group_(std::move(groupName))
        , hover_(*this) {
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setExpanded(true, 1.0f);
    }

    std::function<void(bool expand)> onSetExpanded;

    /** `fold` is the arrow's turn, 0 (folded) .. 1 (open); `expanded` is the state it is heading for. */
    void setExpanded(bool expanded, float fold) {
        if (fold != fold_) {
            fold_ = fold;
            repaint();
        }
        if (expanded != expanded_ || getTitle().isEmpty()) {
            expanded_ = expanded;
            setTitle(group_ + (expanded ? ", expanded" : ", collapsed"));
            setTooltip((expanded ? "Collapse " : "Expand ") + group_);
        }
    }
    bool isExpanded() const noexcept { return expanded_; }
    void setCount(int count) {
        if (count != count_) {
            count_ = count;
            repaint();
        }
    }
    int count() const noexcept { return count_; }
    /** The search query the page is filtering by: the letters of the group's name it matched are highlighted. */
    void setQuery(const juce::String& query) {
        if (query != query_) {
            query_ = query;
            repaint();
        }
    }
    const juce::String& query() const noexcept { return query_; }

    bool keyPressed(const juce::KeyPress& key) override {
        if (key.isKeyCode(juce::KeyPress::leftKey)) {
            if (onSetExpanded)
                onSetExpanded(false);
            return true;
        }
        if (key.isKeyCode(juce::KeyPress::rightKey)) {
            if (onSetExpanded)
                onSetExpanded(true);
            return true;
        }
        if (key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey) {
            triggerClick();
            return true;
        }
        return false;
    }
    void mouseEnter(const juce::MouseEvent& e) override {
        juce::Button::mouseEnter(e);
        hover_.setHovered(true);
    }
    void mouseExit(const juce::MouseEvent& e) override {
        juce::Button::mouseExit(e);
        hover_.setHovered(false);
    }
    void paintButton(juce::Graphics& g, bool, bool) override {
        const auto p = modDotPaletteFor(*this);
        const auto area = juce::Rectangle<float>(0.0f, 0.0f, (float)getWidth(), (float)kHeight).reduced(4.0f, 1.0f);
        g.setColour(p.hover.withAlpha(hover_.value()));
        g.fillRoundedRectangle(area, 6.0f);
        paintModDotChevron(g, juce::Rectangle<float>(8.0f, 8.0f).withCentre({16.0f, (float)kHeight * 0.5f}), fold_,
                           p.muted);
        drawSearchHighlightedText(g, group_, query_, juce::Rectangle<int>(28, 0, getWidth() - 70, kHeight),
                                  juce::Font(juce::FontOptions(12.0f, juce::Font::bold)), p.text,
                                  p.accent.withAlpha(0.28f), p.accent);
        g.setColour(p.muted);
        g.setFont(p.mono(11.0f));
        g.drawText(juce::String(count_), juce::Rectangle<int>(getWidth() - 44, 0, 32, kHeight),
                   juce::Justification::centredRight);
        paintFocusRing(g, area, *this, 6.0f);
    }

private:
    juce::String group_;
    bool expanded_ = true;
    float fold_ = 1.0f;
    int count_ = 0;
    juce::String query_;
    ModDotHoverFade hover_;
};

/** "Expand all" / "Collapse all": the quiet card pill (the Secondary text button). With a glyph (the Back link) it is
 * drawn like a half of the Add source split button: the coloured icon, then the label, on a hover fill. Icon-only (the
 * panels' "Disconnect all"): a square kIconSide button showing just the coloured glyph on the hover fill; `name` is its
 * screen-reader title and tooltip. */
class ModDotLinkButton final : public juce::Button {
public:
    struct IconOnly {};
    static constexpr int kIconSide = 24;

    ModDotLinkButton(const juce::String& text, const juce::String& name,
                     std::optional<ModDotGlyph> glyph = std::nullopt)
        : juce::Button(name)
        , text_(text)
        , glyph_(glyph)
        , hover_(*this) {
        setTitle(name);
        setTooltip(name);
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    ModDotLinkButton(IconOnly, const juce::String& name, ModDotGlyph glyph)
        : ModDotLinkButton(juce::String(), name, glyph) {
        iconOnly_ = true;
    }
    /** A text pill that deletes something: red words, a bin and a red wash (DestructiveRow.h). */
    void setDestructive() {
        destructive_ = true;
        repaint();
    }
    std::optional<ModDotGlyph> glyph() const noexcept { return glyph_; }
    bool isIconOnly() const noexcept { return iconOnly_; }
    int preferredWidth() const {
        if (iconOnly_)
            return kIconSide;
        if (glyph_.has_value())
            return juce::roundToInt(
                       juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(12.5f)), text_)) +
                   kGlyphSize + kGlyphGap + 2 * kGlyphPad;
        return juce::roundToInt(juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(11.5f)), text_)) +
               2 * kPillPadX + (destructive_ ? kDestructiveGlyphSize + kDestructiveGlyphGap : 0);
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if (key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey) {
            triggerClick();
            return true;
        }
        return false;
    }
    void mouseEnter(const juce::MouseEvent& e) override {
        juce::Button::mouseEnter(e);
        hover_.setHovered(true);
    }
    void mouseExit(const juce::MouseEvent& e) override {
        juce::Button::mouseExit(e);
        hover_.setHovered(false);
    }
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        const auto p = modDotPaletteFor(*this);
        if (glyph_.has_value()) {
            const auto area = getLocalBounds().toFloat().reduced(1.0f);
            g.setColour(p.hover.withAlpha(down ? 1.0f : hover_.value()));
            g.fillRoundedRectangle(area, 6.0f);
            if (iconOnly_) {
                paintModDotGlyph(g, *glyph_, getLocalBounds().toFloat().withSizeKeepingCentre(14.0f, 14.0f),
                                 modDotGlyphColour(p, *glyph_, hover_.value()));
                paintFocusRing(g, area, *this, 6.0f);
                return;
            }
            auto inner = getLocalBounds().reduced(kGlyphPad, 0);
            paintModDotGlyph(g, *glyph_, inner.removeFromLeft(kGlyphSize).toFloat().withSizeKeepingCentre(14.0f, 14.0f),
                             modDotGlyphColour(p, *glyph_, hover_.value()));
            inner.removeFromLeft(kGlyphGap);
            g.setColour(p.text);
            g.setFont(juce::Font(juce::FontOptions(12.5f)));
            g.drawText(text_, inner, juce::Justification::centredLeft, true);
            paintFocusRing(g, area, *this, 6.0f);
            return;
        }
        // The quiet card pill (TextLinkRole::Secondary): a raised fill and a border that lift on the hover fade, 20 px
        // high.
        const auto pill = getLocalBounds().toFloat().withSizeKeepingCentre((float)getWidth(),
                                                                           (float)juce::jmin(getHeight(), kPillHeight));
        const float lift = down ? 1.0f : hover_.value();
        // A deleting pill rests on the popover's own ground and takes a red wash on the hover fade.
        g.setColour(destructive_ ? destructiveHoverFill(synth::theme::themeOf(*this)).withMultipliedAlpha(lift)
                                 : p.hover.brighter(0.12f * lift + (down ? 0.13f : 0.0f)));
        g.fillRoundedRectangle(pill, 4.0f);
        g.setColour(synth::theme::controlEdge(synth::theme::themeOf(*this).colors, p.hover)
                        .interpolatedWith(p.text, 0.5f * lift));
        g.drawRoundedRectangle(pill.reduced(0.5f), 4.0f, 1.0f);
        const auto ink = destructive_ ? destructiveInk(synth::theme::themeOf(*this)) : p.text;
        auto words = getLocalBounds();
        if (destructive_) {
            words = words.reduced(kPillPadX, 0);
            const auto bin = words.removeFromLeft(kDestructiveGlyphSize + kDestructiveGlyphGap);
            paintBinGlyph(g, bin.withWidth(kDestructiveGlyphSize).toFloat(), ink);
        }
        g.setColour(ink);
        g.setFont(juce::Font(juce::FontOptions(11.5f)));
        g.drawText(text_, words, juce::Justification::centred);
        paintFocusRing(g, pill, *this, 4.0f);
    }

private:
    // The Secondary text button pill (TextLinkButton.h): 20 px high, 8 px of text pad each side.
    static constexpr int kPillHeight = 20;
    static constexpr int kPillPadX = 8;
    static constexpr int kGlyphSize = 14;
    static constexpr int kGlyphGap = 6;
    static constexpr int kGlyphPad = 10;
    juce::String text_;
    std::optional<ModDotGlyph> glyph_;
    bool iconOnly_ = false;
    bool destructive_ = false;
    ModDotHoverFade hover_;
};

} // namespace synth::ui
