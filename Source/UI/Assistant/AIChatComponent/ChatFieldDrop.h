#pragma once

#include "UI/Layout/FadeVisibility.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth {

/**
 * What the request field takes dropped on it (docs/ai/chat-component.md#selection-as-context): audio files from Finder,
 * a sound dragged from the sound browser (offered as a file, as the other sound targets get it) and an earlier AI card
 * dragged by its card (description "aiCard:<message id>"). The chat panel is the drop target the window finds and
 * forwards every call here (its header must not include this one: the panel's header reaches hundreds of files); the
 * sound drag goes through a SoundDropAdapter held in the .cpp. It takes a drag only while the pointer is over the
 * field's row (`hooks.fieldArea`, in the panel's coordinates), so a drop anywhere else on the panel goes on to whatever
 * lies beneath.
 */
class ChatFieldDrop
    : public juce::FileDragAndDropTarget
    , public juce::DragAndDropTarget {
public:
    explicit ChatFieldDrop(juce::Component& panel);
    ~ChatFieldDrop() override;

    struct Hooks {
        std::function<juce::Rectangle<int>()> fieldArea;  ///< The + button and the field, in the panel.
        std::function<bool(std::int64_t id)> takesCard;   ///< Is message `id` a card a reply can be asked on.
        std::function<void(std::int64_t id)> cardDropped; ///< An earlier AI card was dropped.
        std::function<void(const juce::StringArray& paths)> filesDropped; ///< Audio files only, in drop order.
        std::function<void(bool over)> over; ///< A drag the field takes came over it, or left.
    };
    Hooks hooks;

    /** The drag description of the AI card of message `id`, and the id a description carries (0 for none). */
    static juce::var cardDescription(std::int64_t id);
    static std::int64_t cardIdOf(const juce::var& description);
    /** True for the audio file types a sample chip is made from (wav, aif, aiff, flac, mp3, ogg). */
    static bool isAudioFile(const juce::String& path);
    /** What the last drop did, for test mode: "files: a.wav|b.wav", "card: 12" or empty. */
    const juce::String& lastDrop() const noexcept { return lastDrop_; }

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { setOver(true); }
    void fileDragExit(const juce::StringArray&) override { setOver(false); }
    void filesDropped(const juce::StringArray& files, int, int) override;

    bool isInterestedInDragSource(const SourceDetails& details) override;
    void itemDragEnter(const SourceDetails& details) override;
    void itemDragMove(const SourceDetails& details) override;
    void itemDragExit(const SourceDetails& details) override;
    void itemDropped(const SourceDetails& details) override;

private:
    class SoundDragBridge;

    bool pointerOverField(const juce::Point<int>* at) const;
    void setOver(bool over) {
        if (hooks.over)
            hooks.over(over);
    }

    const juce::Point<int>* dragAt_ = nullptr; // the drag being asked about, where it is (in the panel)
    juce::String lastDrop_;
    juce::Component& panel_;
    std::unique_ptr<SoundDragBridge> bridge_; // a browser sound, offered to this as a file drop
};

/** The accent outline round the request field while a drag it takes is over it: 2 px, the field's corner radius,
 *  fading in and out over 160 ms. No mouse. */
class ChatDropOutline : public juce::Component {
public:
    ChatDropOutline();
    void setOver(bool over) { fade_.setShown(over); }
    bool isOver() const { return fade_.isShown(); }
    void paint(juce::Graphics& g) override;

private:
    synth::ui::FadeVisibility fade_;
};

} // namespace synth
