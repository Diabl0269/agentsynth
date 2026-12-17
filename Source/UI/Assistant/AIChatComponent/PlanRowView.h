#pragma once

#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "ChatNameLinks.h"
#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace synth {

// One change of an edit plan, on one line: "Filter 1   Cutoff   2.0 kHz -> 800 Hz", the old value dimmed and struck
// through, the new one in the accent. The part and the setting give way (with an ellipsis) before the values do. To a
// screen reader the row reads "Filter 1, Cutoff, 2.0 kHz to 800 Hz". Not a Tab stop: the card's Tab order is its
// buttons. The part's name is a link when it is exactly the name of a card, track or clip of the open project
// (ChatNameLinks.h): underlined, hover lights the part, a click selects it, a double click shows it, Cmd adds it; only
// that text takes the mouse, the rest of the row stays click-through; the pointer anywhere on the row (its setting, its
// values) lights the part too, heard through a listener on the row's parent, never by the row taking the mouse.
class PlanRowView : public juce::Component {
public:
    static constexpr int kHeight = 20;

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
        parts.removeEmptyStrings();
        return parts.joinIntoString(", ");
    }

    void paint(juce::Graphics& g) override {
        const juce::Font font(12.0f);
        const juce::Font bold(12.0f, juce::Font::bold);
        auto area = getLocalBounds();
        const auto m = measure();
        g.setFont(bold);
        g.setColour(colours_.textPrimary);
        g.drawText(row_.part, area.removeFromLeft(m.partWidth), juce::Justification::centredLeft, true);
        if (const auto text = linkArea(); !text.isEmpty()) {
            const auto box = text.toFloat();
            if (lit_) {
                g.setColour(colours_.accent.withAlpha(0.16f));
                g.fillRoundedRectangle(box, 2.0f);
            }
            g.setColour(colours_.accent.withAlpha(lit_ ? 1.0f : 0.8f));
            g.fillRect(box.getX(), box.getBottom() - (lit_ ? 2.0f : 1.0f), box.getWidth(), lit_ ? 2.0f : 1.0f);
        }
        g.setFont(font);
        g.setColour(colours_.textMuted);
        g.drawText(row_.setting, area.removeFromLeft(m.settingWidth), juce::Justification::centredLeft, true);
        area.removeFromLeft(4);
        if (row_.before.isNotEmpty()) {
            auto beforeArea = area.removeFromLeft(m.beforeWidth + 2);
            g.setColour(colours_.textMuted.withMultipliedAlpha(0.7f));
            g.drawText(row_.before, beforeArea, juce::Justification::centredLeft, true);
            const float y = (float)beforeArea.getCentreY();
            g.drawLine((float)beforeArea.getX(), y, (float)beforeArea.getX() + (float)m.beforeWidth, y, 1.0f);
            g.setColour(colours_.textMuted);
            g.drawText(" -> ", area.removeFromLeft(m.arrow), juce::Justification::centred, false);
        }
        g.setColour(colours_.accent);
        g.drawText(row_.after, area, juce::Justification::centredLeft, true);
    }

private:
    struct Metrics {
        int partWidth = 0, settingWidth = 0, beforeWidth = 0, arrow = 0;
    };
    static int width(const juce::Font& f, const juce::String& text) {
        return juce::GlyphArrangement::getStringWidthInt(f, text);
    }
    // The values keep their room; part and setting share what is left.
    Metrics measure() const {
        const juce::Font font(12.0f);
        const juce::Font bold(12.0f, juce::Font::bold);
        Metrics m;
        m.arrow = row_.before.isNotEmpty() ? width(font, " -> ") : 0;
        m.beforeWidth = row_.before.isNotEmpty() ? width(font, row_.before) : 0;
        const int valuesWidth = m.beforeWidth + m.arrow + width(font, row_.after);
        const int labelsRoom = juce::jmax(24, getWidth() - valuesWidth - 8);
        m.partWidth = juce::jmin(width(bold, row_.part) + 12, labelsRoom * 2 / 5);
        m.settingWidth = juce::jmin(width(font, row_.setting) + 12, labelsRoom - m.partWidth);
        return m;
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
        const int text = juce::jmin(width(juce::Font(12.0f, juce::Font::bold), row_.part), measure().partWidth - 2);
        return {0, (getHeight() - 14) / 2, juce::jmax(0, text), 14};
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
