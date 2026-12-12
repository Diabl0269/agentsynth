#pragma once

// What a card shows for the sounds a snippet was saved without: "Saved with loop.wav" and a button that searches the
// sound browser for that name. It fades away once something is loaded in their place.

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/TextLinkButton.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class ModuleBase;

namespace synth::ui {

class MissingSoundNotice
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kHeight = 44;

    /** Keeps `notice` in step with `module`: made (as a child of `parent`) only once something is missing, so a card
     *  with nothing missing gains no child. True when it appeared or left, after which the caller places it. */
    static bool sync(std::unique_ptr<MissingSoundNotice>& notice, const ModuleBase& module, juce::Component& parent);

    /** `module` must outlive this. Hidden until refresh() finds a sound still missing. */
    explicit MissingSoundNotice(const ModuleBase& module);

    /** Re-reads the module and fades in or out (no fade for a first look, `animate` false). True when the notice's
     *  shown state changed. */
    bool refresh(bool animate);
    /** Called when a fade-out has finished, for an owner that gives up the notice's room only then. */
    void setOnFadedOut(std::function<void()> callback) { fade_.onHidden = std::move(callback); }
    /** True while a fade is running. */
    bool isFading() const noexcept { return fade_.isFading(); }
    /** Shown or fading in. */
    bool isNeeded() const noexcept { return needed_; }
    /** kHeight while needed, else 0: what a card that grows for the notice adds. */
    static int heightFor(const ModuleBase& module);

    /** What Find searches for: the first missing file's name without its extension. */
    juce::String searchQuery() const;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

    TextLinkButton& getFindButton() noexcept { return find_; }
    juce::String getText() const { return label_.getText(); }
    /** Set by a test; otherwise the press goes to the canvas the card sits on. */
    std::function<void(const juce::String&)> onFindForTest;

private:
    void findPressed();

    const ModuleBase& module_;
    juce::Label label_;
    TextLinkButton find_{"Find in sound browser", juce::Justification::centred, TextLinkRole::Secondary};
    juce::StringArray names_;
    FadeVisibility fade_{this};
    bool needed_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MissingSoundNotice)
};

/** MissingSoundNotice::sync for an owner that must not include this header (the wavetable display). */
bool syncMissingSoundNotice(std::unique_ptr<juce::Component>& slot, const ModuleBase& module, juce::Component& parent);

} // namespace synth::ui
