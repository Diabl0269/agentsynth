#pragma once

#include "SongSectionDetailsText.h"
#include "SongSectionStrip.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// The details of the section opened on a song card's strip, in an area under it (docs/ai/chat-component.md
// #the-song-card). Both cards place this one component. It follows the strip, which owns which section is open: it
// grows down from the strip, cross-fades when the section changes and folds back when it closes (fades only under
// Reduce Motion). It takes no focus: the strip holds the keyboard and reads the details out.
class SongSectionDetails
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    static constexpr float kFontSize = 12.0f;
    static constexpr int kPadX = 10;
    static constexpr int kPadY = 8;
    static constexpr int kRowGap = 5;
    static constexpr int kLabelWidth = 52;
    static constexpr int kColumnGap = 6;
    static constexpr double kMoveMs = 160.0;

    explicit SongSectionDetails(SongSectionStrip& strip);
    ~SongSectionDetails() override;

    /** Gives the plan to the strip and to this area. An open section the plan no longer has closes. */
    void setPlan(const songsteps::SongPlan& plan);

    /** Keeps the open section in `store` (the chat's session), and opens what it holds at once, with no motion. */
    void bind(SongSectionRef& store);

    /** The panel's height now, mid-motion included; 0 when closed. */
    int heightNow(int width) const;
    /** The height the card adds for the panel and `gap` below it, both following the fold. */
    int extraHeight(int width, int gap) const;

    /** The card's height changed. */
    std::function<void()> onHeightChanged;

    void paint(juce::Graphics& g) override;
    void addTestModeState(juce::DynamicObject& into) const override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    // Test hooks.
    juce::String titleText() const { return current_.title; }
    juce::StringArray rowTexts() const;
    bool isOpen() const { return fade_.isShown(); }
    void stepSwitchForTest(float t);

private:
    struct Content {
        juce::String title;
        std::vector<songsteps::SectionDetailRow> rows;
        bool operator==(const Content& o) const { return title == o.title && rows == o.rows; }
    };

    void sync(bool animate);
    int fullHeight(const Content& content, int width) const;
    float shownHeight(int width) const;
    float fold() const;
    void draw(juce::Graphics& g, const Content& content, float alpha) const;
    void changed();

    SongSectionStrip& strip_;
    songsteps::SongPlan plan_;
    SongSectionRef* store_ = nullptr;
    Content current_, previous_;
    float switch_ = 1.0f;      // 0 the previous content, 1 the current
    float switchFrom_ = -1.0f; // the height on screen when the switch began
    juce::VBlankAnimatorUpdater updater_{this};
    synth::ui::AnimationDriver switchDriver_;
    synth::ui::FadeVisibility fade_{this};
};

} // namespace synth
