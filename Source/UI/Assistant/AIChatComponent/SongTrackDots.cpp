#include "SongTrackDots.h"
#include "AI/SongSteps/SongSteps.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/KeyboardTip.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TrackColour.h"

namespace synth {

namespace {

constexpr int kLongestTip = 40;

// The lead says which kind of lead it is however long that is (trimmed to one short line); any other track shows its
// instrument only when both fit on one short line.
bool isLead(const songsteps::PlanTrack& track, const songsteps::SongPlan& plan) {
    return track.role.equalsIgnoreCase("lead") || (plan.melodyTrack.isNotEmpty() && track.name == plan.melodyTrack);
}

// The track's name, with its instrument when both fit on one short line.
juce::String dotTip(const songsteps::PlanTrack& track, bool lead) {
    auto tip = track.name.isNotEmpty() ? track.name : juce::String("Track");
    const auto first = juce::CharacterFunctions::toUpperCase(tip[0]); // not-ui-text: first letter only
    tip = juce::String::charToString(first) + tip.substring(1);
    auto kind = track.instrument.isNotEmpty() ? track.instrument : track.sound;
    const bool adds = kind.isNotEmpty() && !kind.equalsIgnoreCase(track.name);
    if (!adds)
        return tip;
    const auto joined = [&](const juce::String& with) { return tip + juce::String::fromUTF8(" \xC2\xB7 ") + with; };
    if (lead) {
        const int room = kLongestTip - tip.length() - 3;
        const auto fitted = kind.length() > room
                                ? kind.substring(0, room - 1).trimEnd() + juce::String::fromUTF8("\xE2\x80\xA6")
                                : kind;
        return joined(fitted);
    }
    return track.instrument.isNotEmpty() && joined(kind).length() <= kLongestTip ? joined(kind) : tip;
}

} // namespace

class SongTrackDots::Dot
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    Dot(SongTrackDots& owner, int index, const juce::String& tip)
        : owner_(owner)
        , index_(index) {
        setComponentID("songSummaryDot" + juce::String(index));
        setTitle(tip);
        setTooltip(tip);
    }

    void mouseDown(const juce::MouseEvent&) override {
        owner_.tip_->hide();
        owner_.setCurrent(index_);
    }

    void paint(juce::Graphics& g) override {
        g.setColour(owner_.dotColour(index_));
        g.fillEllipse(getLocalBounds().toFloat().withSizeKeepingCentre((float)kDotSize, (float)kDotSize));
    }

private:
    SongTrackDots& owner_;
    const int index_;
};

SongTrackDots::SongTrackDots() {
    setComponentID("songSummaryDots");
    setTitle("Tracks");
    setTooltip("One dot per track, in its timeline colour. Hover one to see which.");
    setWantsKeyboardFocus(true);
    tip_ = std::make_unique<synth::ui::KeyboardTip>(*this);
}

SongTrackDots::~SongTrackDots() = default;

void SongTrackDots::setPlan(const songsteps::SongPlan& plan) {
    tip_->hide();
    dots_.clear();
    names_.clear();
    for (const auto& track : plan.tracks) {
        names_.add(track.name);
        dots_.push_back(std::make_unique<Dot>(*this, (int)dots_.size(), dotTip(track, isLead(track, plan))));
        addAndMakeVisible(*dots_.back());
    }
    current_ = juce::jlimit(0, juce::jmax(0, dotCount() - 1), current_);
    describe();
    resized();
}

juce::Component* SongTrackDots::dot(int index) const { return dots_[(size_t)index].get(); }

// Read at paint time, so a track recoloured since the build shows its colour of now.
juce::Colour SongTrackDots::dotColour(int index) const {
    if (!lookup_)
        return synth::ui::trackPaletteColour(index);
    if (const auto colour = lookup_(names_[index]))
        return *colour;
    return synth::theme::themeOf(*this).colors.textMuted; // the track is no longer in the project
}

int SongTrackDots::heightFor(int width) const {
    if (dots_.empty())
        return 0;
    const int perRow = juce::jmax(1, width / kCell);
    return ((dotCount() + perRow - 1) / perRow) * kCell;
}

void SongTrackDots::resized() {
    const int perRow = juce::jmax(1, getWidth() / kCell);
    for (int i = 0; i < dotCount(); ++i)
        dots_[(size_t)i]->setBounds((i % perRow) * kCell, (i / perRow) * kCell, kCell, kCell);
}

void SongTrackDots::describe() {
    juce::String text = "Left and Right move. Tracks: " + names_.joinIntoString(", ");
    if (current_ < dotCount())
        text << ". Selected: " << dots_[(size_t)current_]->getTooltip();
    setDescription(text);
}

void SongTrackDots::setCurrent(int index) {
    const int next = juce::jlimit(0, juce::jmax(0, dotCount() - 1), index);
    if (next == current_)
        return;
    current_ = next;
    describe();
    repaint();
    if (hasKeyboardFocus(false) && current_ < dotCount())
        juce::AccessibilityHandler::postAnnouncement(dots_[(size_t)current_]->getTooltip(),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void SongTrackDots::paintOverChildren(juce::Graphics& g) {
    if (current_ < dotCount())
        synth::ui::paintFocusRing(g, dots_[(size_t)current_]->getBounds().toFloat(), *this, (float)kCell / 2.0f);
}

bool SongTrackDots::keyPressed(const juce::KeyPress& key) {
    const bool left = key == juce::KeyPress::leftKey;
    if (key == juce::KeyPress::escapeKey)
        return tip_->hide(); // with no tip up, Escape keeps its meaning for the panel
    if (!left && key != juce::KeyPress::rightKey)
        return false;
    setCurrent(current_ + (left ? -1 : 1));
    showTip();
    return true;
}

void SongTrackDots::showTip() {
    if (current_ < dotCount())
        tip_->show(*dots_[(size_t)current_]);
}

// A click already has the hover tip under the pointer.
void SongTrackDots::focusGained(FocusChangeType cause) {
    repaint();
    if (cause != focusChangedByMouseClick)
        showTip();
}

void SongTrackDots::focusLost(FocusChangeType) {
    tip_->hide();
    repaint();
}

} // namespace synth
