// AllEqsShell.h -- what fills the All EQs window (docs/layout/visualizers.md#the-all-eqs-window): the toolbar, the EQ
// list and one EQ's body.
#pragma once

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/SidePane/SidePane.h"
#include "UI/Layout/SidePane/SidePaneToggleButton.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

class EQWindow;

namespace synth::ui {

class AllEqsTrackList;
class EqTrackListHost;

/** The strip along the top, with the button that shows and hides the list. */
class AllEqsToolbar : public juce::Component {
public:
    explicit AllEqsToolbar(SidePane& list);

    SidePaneToggleButton& getListButton() noexcept { return listButton_; }

    void resized() override;
    void paint(juce::Graphics& g) override;

    static constexpr int kHeight = 32;
    /** Narrower than this the button shows its icon alone. */
    static constexpr int kCaptionFrom = 500;

private:
    /** Return presses it; Space goes on to the app, as from every control of a tool window. */
    struct ListButton : SidePaneToggleButton {
        bool keyPressed(const juce::KeyPress& key) override { return ToolbarButton::keyPressed(key); }
    };
    ListButton listButton_;
};

/** The body is rebuilt for every EQ; the list beside it stays. It keeps the EQ's node alive for as long as the body, so
 *  a removal can never free the module under the curve. */
class AllEqsShell : public juce::Component {
public:
    /** `host` must outlive this; `settings` (null: nothing is remembered) too. */
    AllEqsShell(EqTrackListHost& host, juce::PropertiesFile* settings);
    ~AllEqsShell() override;

    /** Destroys the old body, then lets go of its node, then shows `body`, which edits `node`. With no body the window
     *  says there is no EQ. */
    void setBody(std::unique_ptr<EQWindow> body, juce::AudioProcessorGraph::Node::Ptr node);
    EQWindow* getBody() const noexcept { return body_.get(); }
    juce::AudioProcessorGraph::Node* getNode() const noexcept { return node_.get(); }

    AllEqsTrackList& getList() noexcept { return *list_; }
    SidePane& getListPane() noexcept { return pane_; }
    AllEqsToolbar& getToolbar() noexcept { return toolbar_; }
    /** What stands in the body's place; empty while there is a body. */
    juce::String getEmptyText() const;

    /** Escape from the list or the toolbar does what it does in the body: it ends a solo, then a suggestion, then
     *  closes the window. */
    bool keyPressed(const juce::KeyPress& key) override;
    void resized() override;

    static constexpr int kBodyWidth = 820;
    static constexpr int kBodyHeight = 494;
    static const int kMinWidth;
    static const int kMinHeight;

private:
    void makeRoomForList();
    void refreshEmptyText();

    std::unique_ptr<AllEqsTrackList> list_;
    SidePane pane_; // after the list it shows
    AllEqsToolbar toolbar_{pane_};
    juce::Label empty_;
    FadeVisibility emptyShown_{&empty_};
    juce::AudioProcessorGraph::Node::Ptr node_; // before body_, so it goes last
    std::unique_ptr<EQWindow> body_;
    std::optional<FadeVisibility> bodyShown_; // a body that takes the empty text's place fades in

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AllEqsShell)
};

} // namespace synth::ui
