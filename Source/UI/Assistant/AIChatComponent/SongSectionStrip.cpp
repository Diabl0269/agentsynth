#include "SongSectionStrip.h"
#include "SongSectionTip.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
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
        tip_ = tip;
        setDescription(tip);
        setTooltip(tip);
        setMouseClickGrabsKeyboardFocus(true);
    }

    const juce::String& tipText() const { return tip_; }
    /** The open block has no tip: its details are on screen. */
    void setOpenState(bool open, bool canOpen) {
        setTooltip(open ? juce::String() : tip_);
        setMouseCursor(canOpen ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        open_.setShown(open);
        hover_.setShown(isMouseOver() && canOpen);
    }
    /** Lands the wash and the outline where they belong: a block just built, or a card restored by the chat. */
    void settle() {
        open_.snapTo(open_.isShown());
        hover_.snapTo(hover_.isShown());
    }
    float openAmount() const { return open_.value(); }
    float hoverAmount() const { return hover_.value(); }

    void mouseDown(const juce::MouseEvent&) override {
        owner_.tip_->hide();
        owner_.setCurrent(index_);
    }

    void mouseUp(const juce::MouseEvent& e) override {
        if (!e.mods.isPopupMenu() && getLocalBounds().contains(e.getPosition()))
            owner_.toggleOpen(index_);
    }

    void mouseEnter(const juce::MouseEvent&) override { hover_.setShown(owner_.canOpen(index_)); }
    void mouseExit(const juce::MouseEvent&) override { hover_.setShown(false); }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(
            *this, juce::AccessibilityRole::button,
            juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press,
                                                   [this] { owner_.toggleOpen(index_); }));
    }

    void paint(juce::Graphics& g) override {
        g.beginTransparencyLayer(owner_.oldPicture_.incoming());
        paintBlock(g);
        g.endTransparencyLayer();
    }

    void paintBlock(juce::Graphics& g) {
        const auto& theme = synth::theme::themeOf(*this);
        const auto& c = theme.colors;
        // The ringed block's fill steps in, so the accent ring never merges into an accent fill.
        const bool ringed = index_ == owner_.current_ && synth::ui::showsFocusRing(owner_);
        const float step = ringed ? synth::ui::focusRingThickness(theme) + 1.0f : 0.0f;
        const float open = open_.value();
        const float lit = hover_.value();
        if (owner_.look_ == Look::Bar) {
            auto bar = getLocalBounds().toFloat().withSizeKeepingCentre((float)getWidth(), (float)kBarHeight);
            bar = bar.reduced(juce::jmin(step, juce::jmax(0.0f, (bar.getWidth() - 2.0f) / 2.0f)), 0.0f);
            g.setColour(c.border);
            g.fillRoundedRectangle(bar, 2.0f);
            g.setColour(c.accent.withAlpha(0.25f + 0.75f * (float)(energy_ - 1) / 4.0f));
            g.fillRoundedRectangle(bar, 2.0f);
            if (lit > 0.0f) {
                g.setColour(c.textPrimary.withAlpha(0.25f * lit));
                g.fillRoundedRectangle(bar, 2.0f);
            }
            if (open > 0.0f) {
                g.setColour(c.textPrimary.withMultipliedAlpha(open));
                g.drawRoundedRectangle(bar.expanded(0.0f, 2.0f).reduced(0.75f, 0.0f), 3.0f, 1.5f);
            }
            return;
        }
        const juce::Colour fills[] = {c.hueViolet.withAlpha(0.55f), c.accent.withAlpha(0.45f),
                                      c.hueAmber.withAlpha(0.8f), c.hueGreen.withAlpha(0.85f), c.accent};
        const float inset = juce::jmin(step, (float)getWidth() * 0.25f);
        g.setColour(fills[energy_ - 1]);
        g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(inset), 4.0f);
        if (lit > 0.0f) {
            g.setColour(c.textPrimary.withAlpha(0.15f * lit));
            g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(inset), 4.0f);
        }
        if (open > 0.0f) {
            g.setColour(c.textPrimary.withMultipliedAlpha(open));
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(inset + 0.75f), 4.0f, 1.5f);
        }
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
    juce::String tip_;
    synth::ui::FadeAmount hover_{*this}; // the wash under the pointer
    synth::ui::FadeAmount open_{*this};  // the outline of the block whose details are open
};

SongSectionStrip::SongSectionStrip(Look look)
    : look_(look) {
    setComponentID(look == Look::Blocks ? "songPlanSections" : "songSummarySections");
    setTitle("Sections");
    setTooltip("The song's sections in order; a block's width is its length in bars. Hover one to see what plays in "
               "it, click one or press Return for its details.");
    setWantsKeyboardFocus(true);
    tip_ = std::make_unique<synth::ui::KeyboardTip>(*this);
    addChildComponent(oldPicture_);
}

SongSectionStrip::~SongSectionStrip() = default;

void SongSectionStrip::setPlan(const songsteps::SongPlan& plan) {
    juce::String signature;
    for (int i = 0; i < (int)plan.sections.size(); ++i)
        signature << songsteps::sectionTipText(plan, plan.sections[(size_t)i]) << plan.sections[(size_t)i].energy
                  << songsteps::sectionDetailsPlainText(plan, i) << "\n";
    // A card refreshes often; the same sections keep their blocks, tip and hover.
    if (signature == signature_) {
        plan_ = plan;
        return;
    }
    signature_ = signature;
    const auto openBefore = refOf(open_);
    const auto currentBefore = refOf(current_);
    const bool hadOpen = open_ >= 0;
    juce::Image was;
    if (!blocks_.empty() && !getLocalBounds().isEmpty() &&
        synth::ui::FadeVisibility::canAnimateIn(getParentComponent()))
        was = createComponentSnapshot(getLocalBounds());

    tip_->hide();
    blocks_.clear();
    bars_.clear();
    names_.clear();
    plan_ = plan;
    for (const auto& section : plan.sections) {
        blocks_.push_back(
            std::make_unique<Block>(*this, (int)blocks_.size(), section, songsteps::sectionTipText(plan, section)));
        bars_.push_back(juce::jmax(1, section.bars));
        names_.add(section.name);
        addAndMakeVisible(*blocks_.back());
    }
    const int kept = indexOf(currentBefore);
    current_ = juce::jlimit(0, juce::jmax(0, blockCount() - 1), kept >= 0 ? kept : current_);
    open_ = hadOpen ? indexOf(openBefore) : -1;
    if (open_ >= 0 && !canOpen(open_))
        open_ = -1;
    for (int i = 0; i < blockCount(); ++i)
        blocks_[(size_t)i]->setOpenState(i == open_, canOpen(i));
    settleBlocks();
    describe();
    resized();
    if (was.isValid())
        oldPicture_.show(std::move(was));
    if (hadOpen && onOpenChanged)
        onOpenChanged(true);
}

SongSectionRef SongSectionStrip::refOf(int index) const {
    SongSectionRef ref;
    if (index < 0 || index >= names_.size())
        return ref;
    ref.name = names_[index];
    for (int i = 0; i < index; ++i)
        ref.nth += names_[i] == ref.name ? 1 : 0;
    return ref;
}

int SongSectionStrip::indexOf(const SongSectionRef& ref) const {
    int seen = 0;
    for (int i = 0; i < names_.size(); ++i)
        if (names_[i] == ref.name && seen++ == ref.nth)
            return i;
    return -1;
}

bool SongSectionStrip::canOpen(int index) const { return songsteps::sectionHasDetails(plan_, index); }

void SongSectionStrip::applyOpen(int index, bool animate) {
    const int next = canOpen(index) ? index : -1;
    if (next == open_)
        return;
    open_ = next;
    tip_->hide();
    for (int i = 0; i < blockCount(); ++i)
        blocks_[(size_t)i]->setOpenState(i == open_, canOpen(i));
    describe();
    repaint();
    if (onOpenChanged)
        onOpenChanged(animate);
    if (animate && open_ >= 0)
        juce::AccessibilityHandler::postAnnouncement(songsteps::sectionDetailsPlainText(plan_, open_),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void SongSectionStrip::restoreOpen(const SongSectionRef& ref) {
    const int index = indexOf(ref);
    if (index >= 0)
        current_ = index;
    applyOpen(index, false);
    settleBlocks();
    repaint();
}

void SongSectionStrip::settleBlocks() {
    for (auto& b : blocks_)
        b->settle();
}

float SongSectionStrip::openAmount(int index) const { return blocks_[(size_t)index]->openAmount(); }

float SongSectionStrip::hoverAmount(int index) const { return blocks_[(size_t)index]->hoverAmount(); }

juce::Component* SongSectionStrip::block(int index) const { return blocks_[(size_t)index].get(); }

juce::String SongSectionStrip::shownLabel(int index) const { return blocks_[(size_t)index]->shownLabel(); }

// The strip is what holds the keyboard, so its description carries the ringed block's tip.
void SongSectionStrip::describe() {
    juce::String text =
        "Left and Right move, Return opens the details. Sections in order: " + names_.joinIntoString(", ");
    if (current_ < blockCount())
        text << ". Selected: " << blocks_[(size_t)current_]->tipText().replace("\n", ", ");
    if (open_ >= 0)
        text << ". Details shown: " << songsteps::sectionDetailsPlainText(plan_, open_);
    setDescription(text);
}

void SongSectionStrip::setCurrent(int index) {
    const int next = juce::jlimit(0, juce::jmax(0, blockCount() - 1), index);
    if (next == current_)
        return;
    current_ = next;
    describe();
    repaint();
    // With details open the arrows take them along, and they are what gets announced.
    if (open_ < 0 && hasKeyboardFocus(false) && current_ < blockCount())
        juce::AccessibilityHandler::postAnnouncement(blocks_[(size_t)current_]->tipText(),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void SongSectionStrip::resized() {
    oldPicture_.setBounds(getLocalBounds());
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
    if (key == juce::KeyPress::escapeKey) {
        if (open_ >= 0) {
            setOpen(-1);
            return true;
        }
        return tip_->hide(); // with nothing open and no tip up, Escape keeps its meaning for the panel
    }
    if (key == juce::KeyPress::returnKey) {
        if (!canOpen(current_))
            return false;
        toggleOpen(current_);
        return true;
    }
    if (!left && key != juce::KeyPress::rightKey)
        return false;
    setCurrent(current_ + (left ? -1 : 1));
    if (open_ >= 0)
        setOpen(current_);
    showTip();
    return true;
}

void SongSectionStrip::showTip() {
    if (current_ < blockCount() && current_ != open_)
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
