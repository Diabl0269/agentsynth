// AllEqsShell.h -- what fills the All EQs window (docs/layout/visualizers.md#the-all-eqs-window): the toolbar, the EQ
// list and one EQ's body.
#pragma once

#include "AllEqsEditLine.h"
#include "AllEqsToolbar.h"
#include "UI/Layout/FadeVisibility.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

class EQWindow;

namespace synth::ui {

class AllEqsTrackList;
class EqTrackListHost;

/** The body is rebuilt for every EQ; the list beside it stays. It keeps the EQ's node alive for as long as the body, so
 *  a removal can never free the module under the curve. */
class AllEqsShell
    : public juce::Component
    , private juce::KeyListener {
public:
    /** `host` must outlive this; `settings` (null: nothing is remembered) too. */
    AllEqsShell(EqTrackListHost& host, juce::PropertiesFile* settings);
    ~AllEqsShell() override;

    /** Destroys the old body, then lets go of its node, then shows `body`, which edits `node`. With no body the window
     *  says there is no EQ and the toolbar's EQ controls are disabled. */
    void setBody(std::unique_ptr<EQWindow> body, juce::AudioProcessorGraph::Node::Ptr node);
    /** True while the whole song is scanned: the body listens to nothing. A new body starts without. */
    void setScanning(bool scanning);
    /** The first half of a switch: the old body goes, with its hold on the toolbar. Call setBody() after it. */
    void detachBody();
    EQWindow* getBody() const noexcept { return body_.get(); }
    juce::AudioProcessorGraph::Node* getNode() const noexcept { return node_.get(); }

    AllEqsTrackList& getList() noexcept { return *list_; }
    SidePane& getListPane() noexcept { return pane_; }
    AllEqsToolbar& getToolbar() noexcept { return toolbar_; }
    AllEqsEditLine& getEditLine() noexcept { return line_; }
    /** A key the list's filter is about to take; true keeps it from being typed. */
    std::function<bool(const juce::KeyPress&)> onFilterKey;
    /** The list starts to slide in or out, or its width changes. */
    std::function<void()> onListMoved;
    /** A key an open menu of the window does not use: it goes where the body would send it, and Escape only ends a
     *  solo. True when it was used. */
    bool menuKey(const juce::KeyPress& key);
    /** What stands in the body's place; empty while there is a body. */
    juce::String getEmptyText() const;
    /** Says how to get an EQ in the project as the list shows it now. */
    void refreshEmptyText();

    /** Escape from the list or the toolbar does what it does in the body: it ends a solo, then a suggestion, then
     *  closes the window. */
    bool keyPressed(const juce::KeyPress& key) override;
    using juce::Component::keyPressed;
    void resized() override;

    static constexpr int kBodyWidth = 820;
    static constexpr int kBodyHeight = 460;
    static const int kMinWidth;
    static const int kMinHeight;

private:
    bool keyPressed(const juce::KeyPress& key, juce::Component* originating) override; // the filter's
    void makeRoomForList();

    std::unique_ptr<AllEqsTrackList> list_;
    SidePane pane_; // after the list it shows
    AllEqsToolbar toolbar_{pane_};
    AllEqsEditLine line_;
    juce::Label empty_;
    FadeVisibility emptyShown_{&empty_};
    juce::AudioProcessorGraph::Node::Ptr node_; // before body_, so it goes last
    std::unique_ptr<EQWindow> body_;
    std::optional<FadeVisibility> bodyShown_; // a body that takes the empty text's place fades in

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AllEqsShell)
};

} // namespace synth::ui
