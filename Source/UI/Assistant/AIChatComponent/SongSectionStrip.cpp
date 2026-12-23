#include "SongSectionStrip.h"
#include "SongSectionTip.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/KeyboardTip.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <numeric>

namespace synth {

class SongSectionStrip::Block
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    Block(SongSectionStrip& owner, int index, const songsteps::PlanSection& section, const juce::String& tip)
        : owner_(owner)
        , index_(index)
        , name_(section.name)
        , bars_(section.bars)
        , energy_(juce::jlimit(1, 5, section.energy)) {
        // The plan card's blocks are named after their section, the finished card's by position.
        setComponentID(owner.look_ == Look::Blocks ? "songSection:" + section.name
                                                   : "songSummarySection" + juce::String(index));
        setTitle(section.name + ", " + juce::String(section.bars) + " bars");
        setDescription(tip);
        setTooltip(tip);
        setMouseClickGrabsKeyboardFocus(true);
    }

    void mouseDown(const juce::MouseEvent&) override {
        owner_.tip_->hide();
        owner_.setCurrent(index_);
    }

    void paint(juce::Graphics& g) override {
        const auto& theme = synth::theme::themeOf(*this);
        const auto& c = theme.colors;
        // The ringed block's fill steps in, so the accent ring never merges into an accent fill.
        const bool ringed = index_ == owner_.current_ && synth::ui::showsFocusRing(owner_);
        const float step = ringed ? synth::ui::focusRingThickness(theme) + 1.0f : 0.0f;
        if (owner_.look_ == Look::Bar) {
            auto bar = getLocalBounds().toFloat().withSizeKeepingCentre((float)getWidth(), (float)kBarHeight);
            bar = bar.reduced(juce::jmin(step, juce::jmax(0.0f, (bar.getWidth() - 2.0f) / 2.0f)), 0.0f);
            g.setColour(c.border);
            g.fillRoundedRectangle(bar, 2.0f);
            g.setColour(c.accent.withAlpha(0.25f + 0.75f * (float)(energy_ - 1) / 4.0f));
            g.fillRoundedRectangle(bar, 2.0f);
            return;
        }
        const juce::Colour fills[] = {c.hueViolet.withAlpha(0.55f), c.accent.withAlpha(0.45f),
                                      c.hueAmber.withAlpha(0.8f), c.hueGreen.withAlpha(0.85f), c.accent};
        const float inset = juce::jmin(step, (float)getWidth() * 0.25f);
        g.setColour(fills[energy_ - 1]);
        g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(inset), 4.0f);
        g.setColour(energy_ >= 3 ? c.iconInk : c.textPrimary);
        const auto label = shownLabel();
        const auto length = shownBars();
        auto area = getLocalBounds();
        g.setFont(juce::Font(10.0f, juce::Font::bold));
        if (length.isEmpty()) {
            g.drawText(label, area, juce::Justification::centred);
        } else {
            g.drawText(label, area.removeFromTop(area.getHeight() / 2 + 2), juce::Justification::centredBottom);
            g.setFont(juce::Font(9.5f));
            g.drawText(length, area, juce::Justification::centredTop);
        }
    }

    // The full name when it fits, else its first four, else three letters, else nothing (the tooltip and the
    // accessible name carry the full name and bars). Never a single letter, which reads as noise.
    juce::String shownLabel() const {
        const juce::Font font(10.0f);
        const float room = (float)getWidth() - 6.0f;
        for (const auto& candidate : {name_, name_.substring(0, 4), name_.substring(0, 3)})
            if (candidate.length() >= 3 && juce::GlyphArrangement::getStringWidth(font, candidate) <= room)
                return candidate;
        return {};
    }

private:
    // "16 bars" when it fits, else "16", else nothing; the tooltip and the accessible name always carry both.
    juce::String shownBars() const {
        const juce::Font font(9.5f);
        const float room = (float)getWidth() - 4.0f;
        for (const auto& candidate : {juce::String(bars_) + " bars", juce::String(bars_)})
            if (juce::GlyphArrangement::getStringWidth(font, candidate) <= room)
                return candidate;
        return {};
    }

    SongSectionStrip& owner_;
    const int index_;
    const juce::String name_;
    const int bars_;
    const int energy_;
};

SongSectionStrip::SongSectionStrip(Look look)
    : look_(look) {
    setComponentID(look == Look::Blocks ? "songPlanSections" : "songSummarySections");
    setTitle("Sections");
    setTooltip(
        "The song's sections in order; a block's width is its length in bars. Hover one to see what plays in it.");
    setWantsKeyboardFocus(true);
    tip_ = std::make_unique<synth::ui::KeyboardTip>(*this);
}

SongSectionStrip::~SongSectionStrip() = default;

void SongSectionStrip::setPlan(const songsteps::SongPlan& plan) {
    tip_->hide();
    blocks_.clear();
    bars_.clear();
    names_.clear();
    for (const auto& section : plan.sections) {
        blocks_.push_back(
            std::make_unique<Block>(*this, (int)blocks_.size(), section, songsteps::sectionTipText(plan, section)));
        bars_.push_back(juce::jmax(1, section.bars));
        names_.add(section.name);
        addAndMakeVisible(*blocks_.back());
    }
    current_ = juce::jlimit(0, juce::jmax(0, blockCount() - 1), current_);
    describe();
    resized();
}

juce::Component* SongSectionStrip::block(int index) const { return blocks_[(size_t)index].get(); }

juce::String SongSectionStrip::shownLabel(int index) const { return blocks_[(size_t)index]->shownLabel(); }

// The strip is what holds the keyboard, so its description carries the ringed block's tip.
void SongSectionStrip::describe() {
    juce::String text = "Left and Right move. Sections in order: " + names_.joinIntoString(", ");
    if (current_ < blockCount())
        text << ". Selected: " << blocks_[(size_t)current_]->getTooltip().replace("\n", ", ");
    setDescription(text);
}

void SongSectionStrip::setCurrent(int index) {
    const int next = juce::jlimit(0, juce::jmax(0, blockCount() - 1), index);
    if (next == current_)
        return;
    current_ = next;
    describe();
    repaint();
    if (hasKeyboardFocus(false) && current_ < blockCount())
        juce::AccessibilityHandler::postAnnouncement(blocks_[(size_t)current_]->getTooltip(),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void SongSectionStrip::resized() {
    const int n = blockCount();
    if (n == 0)
        return;
    const int total = std::accumulate(bars_.begin(), bars_.end(), 0);
    const float usable = (float)juce::jmax(1, getWidth() - kGap * (n - 1));
    float x = 0.0f;
    for (int i = 0; i < n; ++i) {
        const float w = usable * (float)bars_[(size_t)i] / (float)total;
        const int left = juce::roundToInt(x);
        const int right = i == n - 1 ? getWidth() : juce::roundToInt(x + w);
        blocks_[(size_t)i]->setBounds(left, 0, juce::jmax(2, right - left), getHeight());
        x += w + (float)kGap;
    }
}

void SongSectionStrip::paintOverChildren(juce::Graphics& g) {
    if (current_ < blockCount())
        synth::ui::paintFocusRing(g, blocks_[(size_t)current_]->getBounds().toFloat(), *this, 4.0f);
}

bool SongSectionStrip::keyPressed(const juce::KeyPress& key) {
    const bool left = key == juce::KeyPress::leftKey;
    if (key == juce::KeyPress::escapeKey)
        return tip_->hide(); // with no tip up, Escape keeps its meaning for the panel
    if (!left && key != juce::KeyPress::rightKey)
        return false;
    setCurrent(current_ + (left ? -1 : 1));
    showTip();
    return true;
}

void SongSectionStrip::showTip() {
    if (current_ < blockCount())
        tip_->show(*blocks_[(size_t)current_]);
}

// A click already has the hover tip under the pointer.
void SongSectionStrip::focusGained(FocusChangeType cause) {
    repaint();
    if (cause != focusChangedByMouseClick)
        showTip();
}

void SongSectionStrip::focusLost(FocusChangeType) {
    tip_->hide();
    repaint();
}

} // namespace synth
