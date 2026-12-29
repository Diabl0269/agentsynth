#pragma once

#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "ChatNameLinks.h"
#include "PlanDisplayText.h"
#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace synth {

// The words of one change of an edit plan: a bold subject and its detail ("Filter Cutoff 2.0 kHz -> 800 Hz" with the
// old value dimmed, "Bass 16 notes, bars 1-4"), wrapped to the width, and under it the muted reason when the app did
// something on its own. The group the row sits in says added, removed or updated, so the words do not. To a screen
// reader the row reads "Filter 1, Cutoff, 2.0 kHz to 800 Hz". Not a Tab stop: the card's Tab order is its
// buttons. The part's name is a link when it is exactly the name of a card, track or clip of the open project
// (ChatNameLinks.h): underlined, hover lights the part, a click selects it, a double click shows it, Cmd adds it; only
// that text takes the mouse, the rest of the row stays click-through; the pointer anywhere on the row lights the part
// too, heard through a listener on the row's parent, never by the row taking the mouse.
class PlanRowView : public juce::Component {
public:
    static constexpr int kHeight = 20; // a one-line row

    PlanRowView(const PlanChangeRow& row, int index)
        : row_(row) {
        setComponentID("planRow:" + juce::String(index));
        setInterceptsMouseClicks(true, false); // hitTest leaves all but the part's name to what is beneath
        setTitle(spoken());
    }

    ~PlanRowView() override {
        if (hoverParent_ != nullptr)
            hoverParent_->removeMouseListener(&rowHover_);
        setLit(false);
    }

    void parentHierarchyChanged() override {
        if (hoverParent_ == getParentComponent())
            return;
        if (hoverParent_ != nullptr)
            hoverParent_->removeMouseListener(&rowHover_);
        hoverParent_ = getParentComponent();
        if (hoverParent_ != nullptr)
            hoverParent_->addMouseListener(&rowHover_, true);
    }

    bool hitTest(int x, int y) override { return linkArea().contains(x, y); }
    /** What the row hears from its parent (every pointer move over the parent and its children). */
    juce::MouseListener& rowHoverListener() noexcept { return rowHover_; }
    void mouseMove(const juce::MouseEvent& e) override { setLit(linkArea().contains(e.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { setLit(false); }
    void mouseUp(const juce::MouseEvent& e) override {
        if (const auto part = link(); part && !e.mouseWasDraggedSinceMouseDown())
            synth::namelinks::activate(
                *this, *part,
                e.getNumberOfClicks() > 1
                    ? synth::namelinks::Use::reveal
                    : (e.mods.isCommandDown() ? synth::namelinks::Use::add : synth::namelinks::Use::select));
    }

    void setColours(const synth::theme::Colors& colours) {
        colours_ = colours;
        repaint();
    }

    juce::String spoken() const {
        juce::StringArray parts{row_.part, row_.setting};
        if (row_.before.isNotEmpty())
            parts.add(row_.before + " to " + row_.after);
        else
            parts.add(row_.after);
        parts.addArray(plantext::capitalised(juce::StringArray::fromLines(row_.reason)));
        parts.removeEmptyStrings();
        return parts.joinIntoString(", ");
    }

    /** The height the row needs at `width`: kHeight, or more when its words or its reason wrap. */
    int heightFor(int width) const {
        const auto main = layoutOf(words(), width);
        int height = juce::jmax(kHeight, juce::roundToInt(std::ceil(main.getHeight())) + 4);
        if (row_.reason.isNotEmpty())
            height += juce::roundToInt(std::ceil(layoutOf(reasonWords(), width).getHeight()));
        return height;
    }

    void paint(juce::Graphics& g) override {
        if (const auto text = linkArea(); !text.isEmpty()) {
            const auto box = text.toFloat();
            if (lit_) {
                g.setColour(colours_.accent.withAlpha(0.16f));
                g.fillRoundedRectangle(box, 2.0f);
            }
            g.setColour(colours_.accent.withAlpha(lit_ ? 1.0f : 0.8f));
            g.fillRect(box.getX(), box.getBottom() - (lit_ ? 2.0f : 1.0f), box.getWidth(), lit_ ? 2.0f : 1.0f);
        }
        const auto main = layoutOf(words(), getWidth());
        const float top = main.getNumLines() > 1 ? 2.0f : ((float)kHeight - main.getHeight()) * 0.5f;
        main.draw(g, {0.0f, top, (float)getWidth(), main.getHeight()});
        if (row_.reason.isNotEmpty()) {
            const auto second = layoutOf(reasonWords(), getWidth());
            const float below = juce::jmax((float)kHeight, std::ceil(main.getHeight()) + 4.0f);
            second.draw(g, {0.0f, below - 2.0f, (float)getWidth(), second.getHeight()});
        }
    }

private:
    static juce::Font bold() { return juce::Font(12.0f, juce::Font::bold); }

    // What the group already says ("added", "New module") is left out.
    juce::AttributedString words() const {
        juce::AttributedString text;
        text.setWordWrap(juce::AttributedString::byWord);
        text.append(row_.part, bold(), colours_.textPrimary);
        const auto detail = row_.effect == planplace::Effect::changed ? colours_.textPrimary : colours_.textMuted;
        const auto add = [&](const juce::String& next, juce::Colour colour) {
            if (next.isNotEmpty())
                text.append(" " + next, juce::Font(12.0f), colour);
        };
        if (row_.setting != "New module" && row_.setting != "Module") {
            // A changed setting belongs to the subject ("Filter Cutoff"), so it is bold like the part.
            if (row_.before.isNotEmpty() && row_.setting.isNotEmpty())
                text.append(" " + row_.setting, bold(), colours_.textPrimary);
            else
                add(row_.setting, detail);
        }
        if (row_.before.isNotEmpty()) {
            add(row_.before, colours_.textMuted);
            add(juce::String::fromUTF8("\xE2\x86\x92"), colours_.textMuted);
            add(row_.after, detail);
        } else if (row_.after != "added" && row_.after != "removed") {
            add(row_.after, detail);
        }
        return text;
    }

    juce::AttributedString reasonWords() const {
        juce::AttributedString text;
        text.setWordWrap(juce::AttributedString::byWord);
        const auto lines = plantext::capitalised(juce::StringArray::fromLines(row_.reason));
        text.append(lines.joinIntoString("\n"), juce::Font(10.0f), colours_.textMuted);
        return text;
    }

    static juce::TextLayout layoutOf(const juce::AttributedString& text, int width) {
        juce::TextLayout layout;
        layout.createLayout(text, (float)juce::jmax(24, width));
        return layout;
    }

    // The part when its name is exactly one part of the open project's (never when it is ambiguous or unknown).
    std::optional<synth::namelinks::PartRef> link() const {
        const auto links = synth::namelinks::linksIn(row_.part);
        if (links.size() == 1 && links.front().range == juce::Range<int>(0, row_.part.length()))
            return links.front().part;
        return std::nullopt;
    }

    // Where the part's name is drawn, when it is a link.
    juce::Rectangle<int> linkArea() const {
        if (!link())
            return {};
        const int text = juce::jmin(juce::GlyphArrangement::getStringWidthInt(bold(), row_.part), getWidth());
        return {0, (kHeight - 14) / 2, juce::jmax(0, text), 14};
    }

    void setLit(bool lit) {
        if (lit == lit_)
            return;
        const auto part = link();
        if (!part)
            return;
        lit_ = lit;
        setMouseCursor(lit ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        if (const auto& hooks = synth::namelinks::hooks(); hooks.light)
            hooks.light(*part, lit);
        repaint();
    }

    // Hears the pointer over everything in the row's parent and lights the part while it is anywhere on this row.
    class RowHover final : public juce::MouseListener {
    public:
        explicit RowHover(PlanRowView& row)
            : row_(row) {}
        void mouseMove(const juce::MouseEvent& e) override { note(e); }
        void mouseEnter(const juce::MouseEvent& e) override { note(e); }
        void mouseExit(const juce::MouseEvent& e) override { note(e); }

    private:
        void note(const juce::MouseEvent& e) {
            const auto at = row_.getLocalPoint(e.eventComponent, e.getPosition());
            row_.setLit(row_.getLocalBounds().contains(at) && row_.isVisible());
        }
        PlanRowView& row_;
    };

    PlanChangeRow row_;
    synth::theme::Colors colours_;
    bool lit_ = false;
    RowHover rowHover_{*this};
    juce::Component* hoverParent_ = nullptr;
};

} // namespace synth
