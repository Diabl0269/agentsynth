#include "SongCardSummary.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TrackColour.h"
#include <numeric>

namespace synth {

namespace {
constexpr float kPillFont = 11.0f;
constexpr int kPillPad = 8;
constexpr int kRowGap = 6;
} // namespace

SongCardSummary::SongCardSummary() {
    setInterceptsMouseClicks(false, false);
    setTitle("Song summary");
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
    dots_.clear();
    for (int i = 0; i < tracks; ++i)
        dots_.push_back(synth::ui::trackPaletteColour(i));
    setDescription(pills_.joinIntoString(", ") + ", " + juce::String((int)sections_.size()) + " sections");
    repaint();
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
    int h = stripY(width) + kStripHeight;
    if (!dots_.empty()) {
        const int perRow = juce::jmax(1, (width + kPillGap) / (kDotSize + kPillGap));
        const int rows = ((int)dots_.size() + perRow - 1) / perRow;
        h += kRowGap + rows * kDotSize + (rows - 1) * kPillGap;
    }
    return h;
}

void SongCardSummary::paint(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    const int width = getWidth();
    const juce::Font font{juce::FontOptions{kPillFont}};
    const auto rects = pillRects(width);
    g.setFont(font);
    for (size_t i = 0; i < rects.size() && (int)i < pills_.size(); ++i) {
        const auto r = rects[i].toFloat();
        g.setColour(c.surfaceHi);
        g.fillRoundedRectangle(r, r.getHeight() / 2.0f);
        g.setColour(c.border);
        g.drawRoundedRectangle(r.reduced(0.5f), r.getHeight() / 2.0f, 1.0f);
        g.setColour(c.textMuted);
        g.drawText(pills_[(int)i], rects[i], juce::Justification::centred, false);
    }

    const int y = stripY(width);
    const auto shares = sectionShares();
    const auto strengths = sectionStrengths();
    constexpr float kSegGap = 2.0f;
    float x = 0.0f;
    const float usable = (float)width - kSegGap * (float)juce::jmax(0, (int)shares.size() - 1);
    for (size_t i = 0; i < shares.size(); ++i) {
        const float w = usable * shares[i];
        const juce::Rectangle<float> seg(x, (float)y, w, (float)kStripHeight);
        g.setColour(c.border);
        g.fillRoundedRectangle(seg, 2.0f);
        g.setColour(c.accent.withAlpha(strengths[i]));
        g.fillRoundedRectangle(seg, 2.0f);
        x += w + kSegGap;
    }

    int dotY = y + kStripHeight + kRowGap;
    int dotX = 0;
    for (const auto& colour : dots_) {
        if (dotX + kDotSize > width && dotX > 0) {
            dotX = 0;
            dotY += kDotSize + kPillGap;
        }
        g.setColour(colour);
        g.fillEllipse((float)dotX, (float)dotY, (float)kDotSize, (float)kDotSize);
        dotX += kDotSize + kPillGap;
    }
}

} // namespace synth
