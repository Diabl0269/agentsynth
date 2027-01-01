#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Layout/SidePane/SidePane.h"
#include "UI/Timeline/ChannelChipComponent.h"
#include "UI/Timeline/TimelineRoutingPane/AudioInputMenu.h"
#include "UI/Timeline/TimelineRoutingPane/InputLevelMeter.h"
#include "UI/Timeline/TimelineRoutingPane/TimelineRoutingPaneControls.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include <functional>
#include <memory>
#include <vector>

// TimelineRoutingPane.h (docs/timeline/tracks.md#routing-from-the-side-pane, docs/layout/side-pane.md): the Timeline
// tab's side-pane content. It shows the SELECTED track's routing -- what plays it (its Track In / Track Audio node),
// which MIDI input records into it and where its notes go (MIDI tracks), which audio input it records and whether it
// plays that input live (audio tracks), and which mixer channel its sound ends up in -- like Cubase's Inspector.
//
// A view: it reads the TimelineDoc and the TrackHeaderHost, owns no document state and edits only through host calls
// (bindTrackTo, createAndBindTrackInNode, setMidiDestinationConnected, selectNodeInGraph, revealChannelForTrack,
// performTrackEdit), each one undoable there. It has no timer: the panel calls setTrack()/refresh() on selection,
// document and graph changes and tickMeter() from its existing 15 Hz tick.
class AppUndoManager;

namespace synth::ui {

class BluetoothMicNote;
class ModMatrixPicker;
class TextLinkButton;
class RestoredColourGlide;

class TimelineRoutingPane
    : public juce::Component
    , public SidePaneContent {
public:
    TimelineRoutingPane();
    ~TimelineRoutingPane() override;

    /** Non-owning, may be null (the pane then shows its empty line). Call refresh() after changing either. */
    void setDoc(synth::TimelineDoc* doc);
    /** Non-owning, may be null: the shown track's colour then lands at once instead of easing on an undo or redo. */
    void setUndoManager(AppUndoManager* undo);
    /** Tests: the glide of the shown track's colour (keyed by track id) and the colour the header line is drawn in. */
    RestoredColourGlide& colourGlide() noexcept { return *colourGlide_; }
    juce::Colour getDrawnColour() const;
    /** Non-owning, may be null (rows are then read-only and empty). */
    void setHost(TrackHeaderHost* host);
    /** Shows `track`'s routing (an invalid id shows the "select a track" line) and refreshes. */
    void setTrack(synth::TrackId track);
    synth::TrackId getTrack() const noexcept { return track_; }
    /** Re-reads the document and the host; cheap and idempotent. Message thread. */
    void refresh();
    /** One meter tick from the panel's shared 15 Hz timer: the channel chip's and the audio input's meters. True only
     *  when one repainted (gated like the header's channel chip). */
    bool tickMeter();

    /** Applies a "Canvas node" menu choice (ids as buildTrackBindingMenu documents). Anything else is ignored. */
    void applyBindingMenuChoice(int menuId);
    /** Opens the MIDI-destination picker in a CallOutBox anchored on the "MIDI destinations" button. */
    void openMidiDestinationsPicker();
    /** Opens the MIDI input picker (MidiInputPicker.h) anchored on the Input button. */
    void openMidiInputPicker();
    /** Makes `input` the track's MIDI input as one undoable track edit; an empty one is every input. */
    void applyMidiInput(const TrackHeaderHost::MidiInputDevice& input);
    /** Menu id of the channel menu's "Any channel" (channel N is N + 1). */
    static constexpr int kAnyChannelMenuId = 1;
    /** Applies a channel menu choice as one undoable track edit; anything else is ignored. */
    void applyMidiInputChannelChoice(int menuId);
    /** Applies an audio Input menu choice (AudioInputMenuIds): a pick is one undoable track edit. */
    void applyAudioInputChoice(int menuId);
    /** The Monitor switch's segments, in order: Auto, On, Off (synth::MonitorMode's order). */
    void applyMonitorChoice(int index);

    /** The side pane shows the pane inside a vertical scroller, so a short bottom panel never clips a section. */
    juce::Component& getPaneComponent() override { return scroller_; }
    /** The height the laid-out sections need at the current width (from the last layout). */
    int getContentHeight() const noexcept { return contentHeight_; }
    juce::String getPaneTitle() const override { return "Track routing"; }

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void resized() override;

    // ---- Test seams ----
    /** A real click on "Canvas node" builds the menu and hands it here instead of showing it (the header's
     *  setShowContextMenuHookForTest shape); the test then feeds a chosen id to applyBindingMenuChoice(). */
    void setShowBindingMenuHookForTest(std::function<void(juce::PopupMenu&)> hook) {
        showBindingMenuHook_ = std::move(hook);
    }
    /** The MIDI Input button hands its picker here instead of showing it. */
    void setOpenMidiInputPickerHookForTest(std::function<void(ModMatrixPicker&)> hook) {
        openMidiInputHook_ = std::move(hook);
    }
    /** A real click on the channel or audio Input button hands its built menu here instead of showing it. */
    void setShowInputMenuHookForTest(std::function<void(juce::PopupMenu&)> hook) {
        showInputMenuHook_ = std::move(hook);
    }
    juce::Button& getMidiInputDeviceButtonForTest() noexcept { return midiInputDevice_; }
    juce::Button& getMidiInputChannelButtonForTest() noexcept { return midiInputChannel_; }
    bool isMidiInputShownForTest() const noexcept { return midiInputDevice_.isVisible(); }
    juce::String getMidiInputDeviceTextForTest() const { return view_.inputText; }
    juce::String getMidiInputNoteForTest() const { return view_.inputNote; }
    juce::String getMidiInputChannelTextForTest() const { return view_.inputChannelText; }
    bool isMidiInputDeviceWarningForTest() const noexcept { return midiInputDevice_.isWarning(); }
    juce::Button& getAudioInputButtonForTest() noexcept { return audioInput_; }
    bool isAudioInputShownForTest() const noexcept { return audioInput_.isVisible(); }
    AudioInputRowText getAudioInputTextForTest() const { return view_.audioInput; }
    juce::Label& getBluetoothMicNoteForTest() noexcept;
    CardSegmentedSwitch& getMonitorSwitchForTest() noexcept { return monitorSwitch_; }
    InputLevelMeter& getInputMeterForTest() noexcept { return inputMeter_; }
    /** Replaces launching the picker's CallOutBox when "MIDI destinations" is clicked. */
    void setOpenMidiDestinationsHookForTest(std::function<void()> hook) { openDestinationsHook_ = std::move(hook); }
    /** The picker "MIDI destinations" opens, wired exactly like the real one but never launched. */
    std::unique_ptr<MidiDestinationPicker> createMidiDestinationPickerForTest();
    PaneKeys& getPaneKeysForTest() noexcept { return paneKeys_; }
    juce::Button& getCanvasNodeButtonForTest() noexcept { return canvasNode_; }
    juce::Button& getMidiDestinationsButtonForTest() noexcept { return midiDestinations_; }
    juce::Button& getShowOnCanvasLinkForTest() noexcept;
    juce::Button& getShowInMixerLinkForTest() noexcept;
    ChannelChipComponent& getChannelChipForTest() noexcept { return channelChip_; }
    /** What the pane shows right now, as text; empty when the row is not showing. */
    juce::String getEmptyLineForTest() const { return view_.emptyLine; }
    juce::String getHeaderNameForTest() const { return view_.name; }
    juce::String getKindBadgeForTest() const { return view_.kindBadge; }
    juce::String getCanvasNodeTextForTest() const { return canvasNode_.isVisible() ? canvasNode_.getButtonText() : ""; }
    bool isCanvasNodeWarningForTest() const noexcept { return canvasNode_.isWarning(); }
    juce::String getMissingNoteForTest() const { return view_.missingNote; }
    bool isMidiDestinationsShownForTest() const noexcept { return midiDestinations_.isVisible(); }
    juce::String getMidiDestinationsTextForTest() const {
        return midiDestinations_.isVisible() ? midiDestinations_.getButtonText() : "";
    }
    /** "Channel · <name>", or "No mixer channel" (muted); empty when the Mixer-channel section is not showing. */
    juce::String getChannelTextForTest() const { return view_.channelText; }

private:
    std::unique_ptr<RestoredColourGlide> colourGlide_;
    synth::TrackId colourTrack_; // the track whose colour view_.colour held at the last refresh
    // Everything the pane paints and shows, derived by refresh() and never edited elsewhere.
    struct View {
        bool hasTrack = false;
        juce::String emptyLine; // the single muted line, when there is no routable track
        juce::String name;
        juce::String kindBadge;
        juce::Colour colour;
        bool isMidi = false;
        juce::String canvasNodeText; // the bound node's name, "Not connected" or "<kind> (missing)"
        bool canvasNodeWarning = false;
        bool bound = false;                // the binding resolves to a live node (the canvas link is offered)
        juce::String missingNote;          // the orphaned-binding explanation, or empty
        juce::String midiDestinationsText; // the connected MIDI destinations, comma-joined, or "None"
        juce::String inputText;            // "All MIDI inputs", the input's name, or that name with why it is missing
        juce::String inputNote;            // why the track records nothing from it; empty unless it is missing
        bool inputOnCanvas = false;
        juce::String inputChannelText; // "Any channel" or "Channel N"
        bool isAudio = false;
        AudioInputRowText audioInput;
        bool onlyBluetoothMic = false;
        int meterFirst = 0, meterCount = 0; // the device inputs the level meter shows; no meter when 0
        int monitorIndex = 0;               // a synth::MonitorMode
        bool hasChannel = false;
        juce::String channelText;
    };

    void computeView();
    void applyViewToChildren();
    void layoutSections();
    void setContentHeight(int height);
    void openBindingMenu();
    void showOnCanvas();
    void showInMixer();
    std::unique_ptr<MidiDestinationPicker> buildPicker();
    void computeCanvasNode(const synth::Track& track);
    void computeNotesAndChannel();
    void computeMidiInput(const synth::Track& track);
    void applyMidiInputToChildren();
    void openMidiInputChannelMenu();
    void computeAudioInput(const synth::Track& track);
    std::vector<AudioInputTrackSource> audioInputTrackSources() const;
    AudioInputSwitches audioInputSwitches();
    void applyAudioInputToChildren();
    void openAudioInputMenu();
    int layoutAudioInput(int y, int contentWidth);
    void showInputMenu(juce::PopupMenu& menu, juce::Component& anchor, void (TimelineRoutingPane::*apply)(int));

    // Rows and dividers as laid out by layoutSections(), for paint().
    struct Layout {
        juce::Rectangle<int> header;
        juce::Rectangle<int> canvasNodeHeading;
        juce::Rectangle<int> missingNote;
        juce::Rectangle<int> midiInputHeading, midiInputNote;
        juce::Rectangle<int> audioInputHeading, audioInputNote, monitorHeading;
        float audioAlpha = 1.0f; // the audio Input section's opacity while it fades
        juce::Rectangle<int> midiDestinationsHeading;
        juce::Rectangle<int> mixerChannelHeading;
        juce::Rectangle<int> noChannel;
        juce::Rectangle<int> emptyLine;
        float midiAlpha = 1.0f;      // the MIDI destinations heading's opacity while its section fades
        float inputAlpha = 1.0f;     // the Input heading's, likewise
        float noChannelAlpha = 1.0f; // the "No mixer channel" line's, while the channel row fades
        std::vector<int> dividers;   // y of each 1 px section border
    };

public:
    // Hosts the pane in a Viewport: the pane takes the viewport's width and at least its height, taller when the
    // sections need it (docs/layout/side-pane.md: sections scroll inside the pane). The control the keys reach is
    // scrolled into view.
    class Scroller : public juce::Component {
    public:
        explicit Scroller(TimelineRoutingPane& pane);
        void resized() override { fit(); }
        void fit();
        juce::Viewport& getViewportForTest() { return viewport_; }
        ScrollIntoViewOnFocus& getFollowFocusForTest() { return followFocus_; }

    private:
        TimelineRoutingPane& pane_;
        juce::Viewport viewport_;
        ScrollIntoViewOnFocus followFocus_{viewport_};
    };

private:
    synth::TimelineDoc* doc_ = nullptr;
    TrackHeaderHost* host_ = nullptr;
    synth::TrackId track_;
    View view_;
    Layout layout_;
    // A warning note's font, and its height at `width`: as tall as its words, three lines at most.
    static juce::Font noteFont() { return juce::Font(juce::FontOptions(11.0f)); }
    static int noteHeight(const juce::String& text, int width);
    int contentHeight_ = 0;
    bool fitting_ = false;

    RoutingComboButton canvasNode_{"Canvas node"};
    std::unique_ptr<TextLinkButton> showOnCanvas_;
    RoutingComboButton midiInputDevice_{"MIDI input"};
    RoutingComboButton midiInputChannel_{"Input channel"};
    RoutingComboButton midiDestinations_{"MIDI destinations"};
    RoutingComboButton audioInput_{"Audio input"};
    InputLevelMeter inputMeter_;
    std::unique_ptr<BluetoothMicNote> bluetoothMicNote_;
    CardSegmentedSwitch monitorSwitch_{"Monitor", {"Auto", "On", "Off"}};
    ChannelChipComponent channelChip_;
    std::unique_ptr<TextLinkButton> showInMixer_;
    // One fade per control (the chip and its Show in mixer link go together).
    synth::ui::FadeVisibility canvasNodeFade_{&canvasNode_};
    synth::ui::FadeVisibility showOnCanvasFade_;
    synth::ui::FadeVisibility midiInputFade_{&midiInputDevice_, &midiInputChannel_};
    synth::ui::FadeAmount midiInputNoteFade_{*this};
    juce::String midiInputNote_; // what the note says, kept while it fades out
    synth::ui::FadeVisibility midiDestinationsFade_{&midiDestinations_};
    synth::ui::FadeVisibility audioInputFade_{&audioInput_, &monitorSwitch_};
    synth::ui::FadeVisibility inputMeterFade_{&inputMeter_};
    synth::ui::FadeVisibility channelFade_;
    PaneKeys paneKeys_{*this};

    std::function<void(juce::PopupMenu&)> showBindingMenuHook_;
    std::function<void()> openDestinationsHook_;
    std::function<void(juce::PopupMenu&)> showInputMenuHook_;
    std::function<void(ModMatrixPicker&)> openMidiInputHook_;
    Scroller scroller_{*this}; // last: it views *this, so it must be destroyed first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimelineRoutingPane)
};

} // namespace synth::ui
