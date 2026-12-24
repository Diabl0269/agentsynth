#include "SongCardSummary.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <numeric>

namespace synth {

namespace {
constexpr float kPillFont = 11.0f;
constexpr int kPillPad = 8;
constexpr int kRowGap = 6;
// The strip and the dot squares have clear room of their own above and below what they paint.
constexpr int kStripRoom = (SongSectionStrip::kBarComponentHeight - SongSectionStrip::kBarHeight) / 2;
} // namespace

SongCardSummary::SongCardSummary() {
    setInterceptsMouseClicks(false, true);
    setTitle("Song summary");
    addAndMakeVisible(strip_);
    details_.setComponentID("songSummarySectionDetails");
    addChildComponent(details_);
    addAndMakeVisible(trackDots_);
    details_.onHeightChanged = [this] {
        resized();
        if (onLayoutChanged)
            onLayoutChanged();
    };
}

void SongCardSummary::setPlan(const songsteps::SongPlan& plan) {
    pills_.clear();
    if (plan.bpm > 0)
        pills_.add(juce::String(plan.bpm) + " BPM");
    if (plan.key.isNotEmpty())
        pills_.add(plan.key);
    const int tracks = (int)plan.tracks.size();
    pills_.add(juce::String(tracks) + (tracks == 1 ? " track" : " tracks"));
    sections_.clear();
    for (const auto& s : plan.sections)
        sections_.push_back({juce::jmax(1, s.bars), juce::jlimit(1, 5, s.energy)});
    details_.setPlan(plan);
    trackDots_.setPlan(plan);
    juce::StringArray sectionNames, trackNames;
    for (const auto& section : plan.sections)
        sectionNames.add(section.name);
    for (const auto& track : plan.tracks)
        trackNames.add(track.name);
    setDescription(pills_.joinIntoString(", ") + ". Sections: " + sectionNames.joinIntoString(", ") +
                   ". Tracks: " + trackNames.joinIntoString(", "));
    resized();
    repaint();
}

std::vector<juce::Colour> SongCardSummary::trackDotColours() const {
    std::vector<juce::Colour> out;
    for (int i = 0; i < trackDots_.dotCount(); ++i)
        out.push_back(trackDots_.dotColour(i));
    return out;
}

float SongCardSummary::strengthOf(int energy) { return 0.25f + 0.75f * (float)(juce::jlimit(1, 5, energy) - 1) / 4.0f; }

std::vector<float> SongCardSummary::sectionStrengths() const {
    std::vector<float> out;
    for (const auto& s : sections_)
        out.push_back(strengthOf(s.energy));
    return out;
}

std::vector<float> SongCardSummary::sectionShares() const {
    const int total =
        std::accumulate(sections_.begin(), sections_.end(), 0, [](int sum, const Section& s) { return sum + s.bars; });
    std::vector<float> out;
    for (const auto& s : sections_)
        out.push_back(total > 0 ? (float)s.bars / (float)total : 0.0f);
    return out;
}

std::vector<juce::Rectangle<int>> SongCardSummary::pillRects(int width) const {
    const juce::Font font{juce::FontOptions{kPillFont}};
    std::vector<juce::Rectangle<int>> rects;
    int x = 0, row = 0;
    for (const auto& text : pills_) {
        const int w = juce::GlyphArrangement::getStringWidthInt(font, text) + kPillPad * 2;
        if (x > 0 && x + w > width) {
            x = 0;
            ++row;
        }
        rects.emplace_back(x, row * (kPillHeight + kPillGap), w, kPillHeight);
        x += w + kPillGap;
    }
    return rects;
}

int SongCardSummary::stripY(int width) const {
    int bottom = 0;
    for (const auto& r : pillRects(width))
        bottom = juce::jmax(bottom, r.getBottom());
    return bottom + kRowGap;
}

int SongCardSummary::heightFor(int width) const {
    int h = stripY(width) + SongSectionStrip::kBarComponentHeight - kStripRoom;
    if (trackDots_.dotCount() > 0)
        h += kRowGap - kStripRoom + trackDots_.heightFor(width + 2 * kSideRoom) - kSideRoom + kStripRoom;
    else
        h += kStripRoom;
    return h + details_.extraHeight(width, kRowGap);
}

void SongCardSummary::resized() {
    const int width = juce::jmax(0, getWidth() - 2 * kSideRoom);
    // The bar's top stays kRowGap under the pills.
    strip_.setBounds(kSideRoom, stripY(width) - kStripRoom, width, SongSectionStrip::kBarComponentHeight);
    const int detailsTop = strip_.getBottom() - kStripRoom + kRowGap;
    details_.setBounds(kSideRoom, detailsTop, width, details_.heightNow(width));
    const int dotsTop = detailsTop + details_.extraHeight(width, kRowGap) - kSideRoom;
    trackDots_.setBounds(0, dotsTop, getWidth(), trackDots_.heightFor(getWidth()));
}

void SongCardSummary::paint(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    const int width = juce::jmax(0, getWidth() - 2 * kSideRoom);
    const juce::Font font{juce::FontOptions{kPillFont}};
    const auto rects = pillRects(width);
    g.setFont(font);
    for (size_t i = 0; i < rects.size() && (int)i < pills_.size(); ++i) {
        const auto r = rects[i].translated(kSideRoom, 0).toFloat();
        g.setColour(c.surfaceHi);
        g.fillRoundedRectangle(r, r.getHeight() / 2.0f);
        g.setColour(c.border);
        g.drawRoundedRectangle(r.reduced(0.5f), r.getHeight() / 2.0f, 1.0f);
        g.setColour(c.textMuted);
        g.drawText(pills_[(int)i], rects[i].translated(kSideRoom, 0), juce::Justification::centred, false);
    }
}

} // namespace synth
