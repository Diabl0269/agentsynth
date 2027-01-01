#pragma once

#include "AppUndoManager.h"
#include "MacroSet.h"
#include "Modules/MacroPortShape.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Graph/GraphEditor/GraphEditorTypes.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Macros/MacroCardComponent/MacroCardPortGlide.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

class GraphEditor; // Forward declaration
class ModuleComponent;
namespace synth {
class CardBody;
class MacroCardFaceGrowth;
class MacroFaceBodyHost;
struct MacroFaceHeader;
} // namespace synth
namespace synth::ui {
class FadeVisibility;
class MacroSnapshotsHost;
class ShownFade;
class SnapshotsCard;
struct SnapshotControl;
} // namespace synth::ui
namespace synth::ui::asksynthy {
struct ControlRef; // Forward declaration: see UI/Assistant/AskSynthyControl.h
}
namespace synth::theme {
struct Colors;
}

namespace synth::cardbody {
struct BodyGeometry;
}

/** The collapsed on-canvas representation of a synth::Macro — "a macro reads as one
 *  card on the canvas". One instance per collapsed macro, owned by GraphEditor's
 *  GraphContentComponent exactly like a ModuleComponent, and only ever visible while its macro
 *  is collapsed (GraphEditor::syncMacroCards hides it otherwise).
 *
 *  Deliberately NOT a ModuleComponent: a macro has no processor, no ports, no jacks — it is
 *  pure presentation over a GraphEditor::MacroSet entry. Body-drag mirrors ModuleComponent's own
 *  (ComponentDragger + GraphEditor::beginSelectionDrag/dragSelectionBy/finalizeSelectionDrag) so
 *  dragging the card moves every one of its (hidden) members via the exact same group-drag path
 *  a plain multi-select drag uses — see GraphEditor::beginMacroCardDrag.
 *
 *  Also a juce::TooltipClient: hovering a collapsed card shows its member
 *  module names, since the content preview drawn on the card is too small to read as text. */
class MacroCardComponent
    : public juce::Component
    , public juce::TooltipClient
    , public synth::testmode::StateSource
    , public synth::ui::KeyboardContextMenuProvider {
public:
    MacroCardComponent(GraphEditor& owner, juce::String macroId);
    ~MacroCardComponent() override;

    const juce::String& getMacroId() const noexcept { return macroId; }
    /** The control on its face that is or holds a component, on the member module it sets, for the AI panel. */
    std::optional<synth::ui::asksynthy::ControlRef> controlAt(const juce::Component& within) const;

    /** Test mode: the macro's `name` and `collapsed` flag, and `members` (its direct member count). */
    void addTestModeState(juce::DynamicObject& into) const override;

    /** Whether this card's own body drag (mouseDown -> beginMacroCardDrag) is currently armed —
     *  GraphEditor::syncMacroCards() checks this before destroying an orphaned card so a macro that
     *  vanishes mid-drag cancels the drag rather than leaving it stuck with no mouseUp ever
     *  coming. */
    bool isBodyDragActive() const noexcept { return bodyDragActive; }
    /** Drops an armed body drag without a drop (GraphEditor::cancelMacroUnitDrag): back at its press position. */
    void abandonBodyDrag();

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override; // arms hoveredPortUuid_ (see below)
    void mouseExit(const juce::MouseEvent& e) override; // clears hoveredPortUuid_

    /** Newline-separated member module names, capped so a huge macro doesn't produce an
     *  unreadable tooltip. */
    juce::String getTooltip() override;

    /** The card's own "N modules[, M ports]" line (
     * docs/macros/ports.md#member-counts-report-modules-not-ports) — a MODULE count, excluding port
     * nodes, with the port count named alongside it (never silently dropped) whenever the macro actually has one.
     * Public so a test can pin the exact text against the crossing-cable scenario (group 2 modules with a crossing
     * cable -> 2 auto-created ports -> must read "2 modules", never "4 modules"), the same accessor
     *  pattern getTooltip() above already uses. Empty if `macroId` doesn't resolve. */
    juce::String getModuleCountText() const;

    /** Card-local strip the member preview boxes are laid out in (macro_preview::boxes). */
    juce::Rectangle<int> getPreviewArea() const;

    // ---- The face (MacroCardFace.cpp; docs/layout/macro-cards.md#a-folded-macro-with-a-face) -----------------------
    /** True while the card draws its macro's face (a folded macro that has one) instead of the preview boxes. */
    bool isShowingFace() const noexcept { return faceBody_ != nullptr; }
    /** Builds, rebuilds or drops the face body to match the macro now; GraphEditor::syncMacroCards calls it before it
     *  sizes the card. A body bound to a member that went is never kept. */
    void syncFace();
    /** After the card took its bounds and rows: glides to a face that got or lost controls at its end. */
    void settleFaceGrowth(bool animate);
    synth::MacroCardFaceGrowth& faceGrowthForTest() noexcept { return *faceGrowth_; }
    /** The size the faced card has: its width step and the body's measured height; {0, 0} without a face. */
    juce::Point<int> getFaceSize() const;
    /** Lays the face out `width` wide, as tall as that makes it: Edit Layout measuring a width. Stores nothing. */
    void layOutAtWidth(int width);
    /** How many controls the face shows. */
    int getFaceControlCount() const;
    /** Where the open macro's own fold control (the hull's collapse button) is, in this card's coordinates: test mode's
     *  `macroCard:<name> > fold`. Empty while the macro is folded. */
    juce::Rectangle<int> getFoldControlBoundsForTest() const;
    /** The card-local bounds of each preview's controls on the face, one box per entry of `memberUuids` (the uuids that
     *  stand for that preview); the card's centre for one with none (macro_preview::faceBoxes). */
    std::vector<juce::Rectangle<float>> faceMemberBoxes(const std::vector<std::set<juce::String>>& memberUuids) const;
    /** Destroys the face body now. `processorsAlive` false when the members' parameters are already freed. */
    void dropFaceBody(bool processorsAlive = true);
    /** True when a face control is bound to a processor of `nodes` (a removal or restore is about to free them). */
    bool faceBoundTo(const std::vector<juce::AudioProcessorGraph::NodeID>& nodes) const;
    /** The body's controls changed what the card shows (a condition flipped): re-measure and re-lay out. */
    // ---- The layout editor over the face (OnCardSurface) ----
    synth::CardBody* getCardBody() const;
    synth::cardbody::BodyGeometry bodyGeometry() const;
    /** While held, a resize leaves the face where it is (the editor places it). */
    void setLayoutHeld(bool held) noexcept;
    /** `callback` runs when the face is rebuilt while the card stays (a module card is replaced instead). */
    void setBodyRebuiltCallback(std::function<void()> callback);

    void faceContentChanged();
    /** The face's height changed: the card takes its new size and neighbours make room. */
    void faceResized();
    /** The face moved something cables hang on. */
    void faceCableEndsMoved();
    bool faceRefusesEdit() const;
    const synth::CardBody* getFaceBody() const noexcept { return faceBody_.get(); }
    // The face's controls behaving as on their own modules (MacroFaceControls.cpp).
    /** The editor's tick: the Poly switch, the rings, the MIDI badges, the automated markers and the armed outline. */
    void tickFace();
    /** One ring frame; true when a ring was repainted. */
    bool tickFaceRings();
    /** Draws (or, with an empty `paramId`, clears) the armed MIDI Learn outline on the face control of that node. */
    void setFaceMidiLearnArmed(juce::AudioProcessorGraph::NodeID node, const juce::String& paramId);
    /** Shows a face control's menu, beside `screenAnchor` when given, else at the pointer. */
    void showFaceMenu(juce::PopupMenu& menu, std::optional<juce::Rectangle<int>> screenAnchor);
    juce::Button* getPolyPill() const noexcept { return polyPill_.get(); }
    /** The card's Edit button (opens Edit Layout, as the right-click item does); null while the card shows no face. */
    juce::Button* getEditButton() const noexcept { return editButton_.get(); }
    /** The fold arrow at the card's right end: it opens the macro. */
    juce::Button* getFoldButton() const noexcept { return foldButton_.get(); }
    /** The height of the title strip across a faced card's top, as drawn now; the jacks start under it. */
    int titleStrip() const;
    /** How tall what stands between the port names is (the macro's own knobs or the live wave); 0 with nothing there.
     */
    int betweenHeight() const;
    /** The live wave between the port names; null until a face asks for one. */
    juce::Component* getLiveWave() const noexcept { return wave_.get(); }
    /** The y the title, the bypass and mute dots and both buttons are centred on. */
    int headerCentreY() const;
    /** Where the header's free room ends, left of the bypass and mute dots, on the header line. */
    juce::Point<int> headerRoomEnd() const;
    /** The controls the keys walk: the face's in reading order, then the Edit button and the fold arrow. */
    std::vector<juce::Component*> getFaceKeyboardControls() const;
    /** Moves keyboard focus to the first of them; false when none shows. */
    bool enterFaceFromKeyboard();
    bool keyPressed(const juce::KeyPress& key) override;
    bool showContextMenuForKeyboardFocus() override;
    /** The card's own right-click menu, beside the card: the menu key with this folded macro selected. */
    void showCardMenuFromKeyboard();
    /** Test seam: the face control that counts as focused, where a headless test has no window to focus in. */
    void setFaceFocusForTest(juce::Component* control) { focusForTest_ = control; }
    void resized() override;
    void lookAndFeelChanged() override; // the face's waveform glyphs take the new theme

    // ---- The macro's snapshots (MacroCardSnapshots.cpp; docs/modules/snapshots.md#on-a-macros-card) ----
    /** The card's Snapshots button and panel. */
    synth::ui::SnapshotsCard& getSnapshotsCard() const noexcept { return *snapshots_; }
    /** GraphEditor::syncMacroCards calls it for every card: the macro, its modules or its snapshots may be others. */
    void syncSnapshots();
    /** The face's controls a snapshot may drive. */
    std::vector<synth::ui::SnapshotControl> faceSnapshotControls() const;
    /** Moves the keys to `target` (a headless test that set a focus records it instead). */
    void focusForKeyboard(juce::Component& target);
    juce::AudioProcessorGraph::NodeID armedNode() const noexcept { return armedNode_; }
    const juce::String& armedParamId() const noexcept { return armedParamId_; }
    double armedSinceMs() const noexcept { return armedSinceMs_; }

    /** Opens the inline rename editor over the card. Public so a test can drive it without
     *  synthesising a right-click + menu selection. */
    void beginRename();
    void finishRename(bool commit);
    bool isRenamingTitle() const noexcept { return nameEditor != nullptr; }

    /** Test accessors for the private layout functions below — so a test can assert the title
     *  row (and its double-click rename zone) never overlaps a bypass/mute badge slot, without
     *  duplicating either rectangle's arithmetic. */
    juce::Rectangle<float> getToggleBadgeBoundsForTest(bool mute) const { return getToggleBadgeBounds(mute); }
    juce::Rectangle<int> getTitleRowBoundsForTest() const { return getTitleRowBounds(); }

    /** Replaces what a real right-click does with the menu showContextMenu() built — in place of
     *  the real showMenuAsync() (which opens a real popup and, on a headless Linux CI runner with
     *  no display, segfaults inside juce::PopupMenu::HelperClasses::MenuWindow — the exact issue
     *  ModuleComponent::setShowContextMenuHookForTest's own comment documents). A null hook
     *  restores the real behaviour rather than leaving the seam disarmed. A test installs a
     *  capturing hook to inspect the menu the real mouseDown() gesture actually built — including
     *  the addCandidateSelection it was passed — without ever opening a popup. */
    void setShowContextMenuHookForTest(std::function<void(juce::PopupMenu&)> hook) {
        showContextMenuHook_ = hook ? std::move(hook) : [this](juce::PopupMenu& m) { showMenuByDefault(m); };
    }

    bool setPortColourPreview(const juce::String& nodeUuid, juce::Colour c); // live jack preview; true iff moved
    bool clearPortColourPreview(const juce::String& nodeUuid);               // true iff it had been armed
    bool hasPortColourPreviewForTest(const juce::String& nodeUuid) const;
    juce::Colour resolvePortJackColour(const juce::String& nodeUuid, const std::optional<juce::Colour>& stored,
                                       juce::Colour kindTint) const; // preview -> stored -> kindTint

    // The '+' button's kind/shape choice menu, RETURNED rather than shown — see the .cpp
    // definition for the choice list and why it doesn't show the popup itself.
    juce::PopupMenu buildAddPortMenu(bool isInput);

    // Test accessors for the '+'/'-' hit-testing below — same *ForTest pattern as above.
    juce::Rectangle<float> getAddPortButtonBoundsForTest(bool isInput) const { return getAddPortButtonBounds(isInput); }
    juce::Rectangle<float> getRemovePortButtonBoundsForTest(bool isInput) const {
        return getRemovePortButtonBounds(isInput);
    }
    juce::String getHoveredPortUuidForTest() const { return hoveredPortUuid_.value_or(juce::String()); }

    /** Where a cable hovering this card would land: one of the card's ports, or a new port on `isInput`'s side. */
    struct CableDropHint {
        bool newPort = false;
        bool isInput = true;
        juce::String portUuid;
        int visibleJack = -1;
        bool operator==(const CableDropHint& o) const noexcept {
            return newPort == o.newPort && isInput == o.isInput && portUuid == o.portUuid &&
                   visibleJack == o.visibleJack;
        }
    };
    /** Set on every drag tick; repeating the same hint keeps its fade going. `instant` drops the fade. */
    void setCableDropHint(std::optional<CableDropHint> hint, bool instant = false);
    const std::optional<CableDropHint>& getCableDropHint() const noexcept { return cableDropHint_; }
    float getCableDropHintAlphaForTest() const;

    /** Fades `portUuid`'s row in (dot and name) as a cable lands on it; a port that is not entering shows fully. */
    void growInPort(const juce::String& portUuid);
    float getPortShown(const juce::String& portUuid) const;
    void stepPortEnterForTest(double ms);

    /** Called by GraphEditor::syncMacroCards on every pass. Compares the card's rows with the ones it showed last pass
     *  and, when `animate` (the card was on screen before and after the pass), grows in each new row and keeps a ghost
     * of each row that went from the bottom of its side (an undo, '-' or a port delete) to fade and shrink away.
     *  Otherwise it just takes the rows as they are and drops any ghost. */
    void refreshPortRows(bool animate);
    /** How many ghost rows are drawn now, and how shown they are (1 = whole, 0 = gone). */
    int getLeavingPortRowCountForTest() const noexcept { return (int)leavingRows_.size(); }
    float getLeavingPortShownForTest() const;
    void stepPortExitForTest(double ms);

    /** The glide of a port shape change (a stereo split or join): where rows and cable ends are drawn now. */
    const synth::ui::MacroCardPortGlide& portGlide() const noexcept { return *portGlide_; }
    void stepPortGlideForTest(double ms) { portGlide_->stepForTest(ms); }
    /** Leaves out of a cable retract/grow diff the cables a card's port glide moves. */
    static void dropCablesPortGlidesCarry(std::vector<graph_editor_types::VisibleCable>& cables,
                                          const juce::OwnedArray<MacroCardComponent>& cards,
                                          const std::vector<juce::AudioProcessorGraph::Connection>& connections);
    /** True while a glide draws the follower-to-follower edge `c`, not drawn at rest: a Dual I/O glide on `src` or
     *  `dst` (either may be null), or a card's port glide joining a Right leg. */
    static bool followerIsCarried(const ModuleComponent* src, const ModuleComponent* dst,
                                  const juce::OwnedArray<MacroCardComponent>& cards,
                                  const juce::AudioProcessorGraph::Connection& c);

private:
    using RowPicture = synth::ui::MacroPortRow;
    std::vector<RowPicture> currentRowPictures() const;
    void paintLeavingRows(juce::Graphics& g, const synth::theme::Colors& themeColors);

    /** `priorSelection`: whatever was selected right before mouseDown's own reselect —
     *  see GraphEditor::buildMacroMenu's addCandidateSelection comment for why this must be
     *  captured by the caller rather than read fresh in here. */
    void showContextMenu(const std::vector<juce::AudioProcessorGraph::NodeID>& priorSelection);

    // Set in the constructor to `[](juce::PopupMenu& m) { m.showMenuAsync(...); }`; a test replaces
    // it via setShowContextMenuHookForTest() — see that setter's comment.
    std::function<void(juce::PopupMenu&)> showContextMenuHook_;

    // ---- The header: name, bypass and mute dots, Edit, fold arrow (MacroCardHeader.cpp) ----
    void makeFoldButton();
    void foldButtonClicked();
    void placeHeaderButtons();
    /** The name (unless its editor is open over it) and the two dots. */
    void paintHeader(juce::Graphics& g, const synth::Macro& macro, const synth::theme::Colors& themeColors);
    juce::Font titleFont() const;
    bool titleIsCut() const;
    int titleIconRoom() const; // the icon before the name and its gap; 0 without one
    synth::MacroFaceHeader faceHeader() const;
    // A title size change under way: the strip goes from one height to the other as the card does.
    struct StripGlide {
        int fromStrip = 0;
        int fromHeight = 0;
        int toStrip = 0;
        int toHeight = 0;
    };
    std::optional<StripGlide> stripGlide_;
    int cabledStrip_ = 0; // the strip the cables were last told about
    void dropStaleStripGlide();

    // ---- The Snapshots button (MacroCardSnapshots.cpp) ----
    void makeSnapshots();
    void placeSnapshotsButton();
    int snapshotsSlot() const;
    bool pressSnapshotsDot(const juce::MouseEvent& e);
    std::unique_ptr<juce::MouseListener> snapshotsMenuPress_; // outlives the button it listens to
    std::unique_ptr<synth::ui::SnapshotsCard> snapshots_;     // made with the card
    synth::ui::MacroSnapshotsHost* snapshotsHost_ = nullptr;

    // ---- Between the port names (MacroCardBetween.cpp) ----
    void syncWave();
    void placeBetween(); // the wave and, unless Edit Layout holds the face, the band's knobs
    void dropWave();
    std::unique_ptr<juce::Component> wave_; // a ScopeComponent on the first audio output
    std::unique_ptr<synth::ui::FadeVisibility> waveFade_;
    juce::AudioProcessorGraph::NodeID waveNode_;
    const juce::AudioProcessor* waveProcessor_ = nullptr;

    /** One bypass/mute indeterminate-indicator badge's bounds (docs/macros/ports.md
     *  docs/macros/ports.md#bypass-and-mute), just left of the header's buttons — `mute=false` is the outer (bypass)
     * slot, `true` the inner (mute) slot nearer the buttons. The slots never move with what is lit, so paint()
     * and getTitleRowBounds() (which reserves room for both slots so a long macro name can never paint under them) read
     * the SAME rectangles a test can assert against — the same "one layout definition" principle macroCardPortLayout
     * applies to port jacks. */
    juce::Rectangle<float> getToggleBadgeBounds(bool mute) const;

    // Shared by getToggleBadgeBounds() and getTitleRowBounds() so the badge size/spacing can
    // never drift between where a badge is drawn and how much of the title row is reserved for it.
    static constexpr float kToggleBadgeSize = 8.0f;
    static constexpr float kToggleBadgeGap = 6.0f;

    /** The title row's hit zone, in this card's local bounds — the SAME rectangle paint() draws
     *  the name into, so a double-click's rename zone can never
     *  drift from what is drawn. paint() and mouseDoubleClick() both call this rather than
     *  computing the rect separately. */
    juce::Rectangle<int> getTitleRowBounds() const;

    // The middle column between the two port strips (title, preview, count), card-local.
    juce::Rectangle<int> getContentArea() const;

    // Both strips, the jacks, the names, the '+'/'-' pair and the hovered-jack ring
    // (MacroCardComponentPorts.cpp).
    void paintPortStrips(juce::Graphics& g, const synth::Macro& macro, const synth::theme::Colors& themeColors);
    // The cable drop hint at its current fade (MacroCardComponentPorts.cpp).
    void paintCableDropHint(juce::Graphics& g, const synth::Macro& macro, const synth::theme::Colors& themeColors);

    // Opacity of the port names, '-' glyph and inner dividers at the canvas zoom (0 = dots only); the strips keep
    // their width.
    float portNameAlpha() const;

    // The '+' / '-' buttons at the foot of each strip. '-' is empty when the side has no port or
    // names are hidden. Both are card-local.
    juce::Rectangle<float> getAddPortButtonBounds(bool isInput) const;
    juce::Rectangle<float> getRemovePortButtonBounds(bool isInput) const;
    // The '-' slot regardless of zoom (what paint fades); getRemovePortButtonBounds is clickable only once >= half
    // faded in.
    juce::Rectangle<float> removePortButtonSlot(bool isInput) const;

    // Deletes the bottom port on one side, through the same path the port panel's Delete port uses.
    void removeBottomPort(bool isInput);

    // The release of a press that landed on a port dot without becoming a cable: a plain click opens the port
    // connections panel for that port's node (PortPanelController); a modified click is the controller's to ignore.
    void portReleased(const juce::MouseEvent& e);
    // A press on a port dot (docs/macros/ports.md#how-a-port-is-drawn): past the click threshold it pulls a cable out
    // of the port's own (hidden) node through GraphEditor::beginConnectionDrag, as a module's jack does; released in
    // place it opens the port panel. armPortPress is false when the press missed every dot.
    struct PortPress {
        juce::AudioProcessorGraph::NodeID node;
        int jack = 0;
        bool isInput = false;
        bool isMidi = false;
        bool cableStarted = false;
    };
    bool armPortPress(const juce::MouseEvent& e);
    void startBodyDrag(const juce::MouseEvent& e);
    void dragPortPress(const juce::MouseEvent& e);
    std::optional<PortPress> portPress_;
    // Folds away this card's own port panel (and a deferred open) before the card expands or hides.
    void closeOwnPortPanel();
    // A double-click on a port dot that has exactly one cable (with "double-click a port to disconnect" on)
    // disconnects it; true when it did, so the card does not also expand.
    bool disconnectOnlyCableAt(const juce::MouseEvent& e);
    // The tooltip of a hovered jack: "<name>: output. Nothing connected inside" or "... Inside: <module> . <port>".
    juce::String portTooltip(const juce::String& nodeUuid, int visibleJack);

    // The port the mouse rests over, kept fresh by mouseMove()/mouseExit() — see those.
    std::optional<juce::String> hoveredPortUuid_;
    bool hoveredCutTitle_ = false; // the pointer is on a name too long for its row: the tooltip gives it whole
    int hoveredPortJack_ = -1;     // the hovered row's MacroCardPort::visibleJack (-1 = whole port)

    GraphEditor& owner;
    juce::String macroId;

    juce::ComponentDragger dragger;
    juce::Point<int> dragStartPosition;
    bool bodyDragActive = false;
    bool heldCmdPress_ = false; // a Cmd press, neither a click nor a drag yet

    std::unique_ptr<juce::TextEditor> nameEditor;

    std::optional<std::pair<juce::String, juce::Colour>> portColourPreview_; // the open picker's one port

    std::optional<CableDropHint> cableDropHint_; // what a hovering cable would do now
    std::optional<CableDropHint> paintedHint_;   // what is drawn while the hint fades out
    std::unique_ptr<synth::ui::ShownFade> hintFade_;
    juce::String enteringPortUuid_; // the row growInPort is fading in
    std::unique_ptr<synth::ui::ShownFade> portEnterFade_;
    std::vector<RowPicture> shownRows_;   // the rows the last syncMacroCards pass drew
    std::vector<RowPicture> leavingRows_; // rows of removed ports, drawn while portExitFade_ goes 1 -> 0
    std::unique_ptr<synth::ui::ShownFade> portExitFade_;
    std::unique_ptr<synth::ui::MacroCardPortGlide> portGlide_; // made with the card

    // The face: the body (which owns its host), and what it was built from so a sync can tell it is stale.
    void releaseFaceBody(bool processorsAlive); // the body alone: the wave stays for the next one
    void paintFace(juce::Graphics& g);
    void layoutFace();
    int faceBodyTop() const;
    int faceMeasuredHeight() const;
    int faceHeightAt(int width) const;
    void nameFaceControls();
    /** Frees the face body where CardBody is a complete type, so this header and its includers never need it. */
    struct FaceBodyDeleter {
        void operator()(synth::CardBody* body) const noexcept;
    };
    std::unique_ptr<synth::CardBody, FaceBodyDeleter> faceBody_;
    synth::MacroFaceBodyHost* faceHost_ = nullptr;
    synth::MacroFaceRef builtFace_;
    std::vector<const juce::AudioProcessor*> faceProcessors_;
    std::unique_ptr<synth::MacroCardFaceGrowth> faceGrowth_; // made with the card
    juce::String captionsOfFace() const;
    void faceRebuilt(); // tells an open layout editor its outlines are stale
    juce::String faceCaptions_;
    bool faceHeld_ = false;
    std::function<void()> onFaceRebuilt_;

    void showMenuByDefault(juce::PopupMenu& menu) {
        menu.showMenuAsync(synth::ui::contextMenuOptions(menuAnchor_)); // the pointer's without an anchor
    }
    std::optional<juce::Rectangle<int>> menuAnchor_; // set while a keyboard-opened face menu is built
    juce::Component* faceKeyboardFocus() const;
    juce::Component::SafePointer<juce::Component> focusForTest_;
    void syncPolyPill();
    void syncEditButton();
    void facePolyClicked();
    std::unique_ptr<juce::ToggleButton> foldButton_; // a synth::ui::CardIconToggle, made with the card
    std::unique_ptr<juce::ToggleButton> editButton_; // another; the card's own while it has a face
    std::unique_ptr<juce::ToggleButton> polyPill_;   // a MacroFacePolyPill; the card's own, so a face rebuild keeps it
    juce::AudioProcessorGraph::NodeID armedNode_;
    juce::String armedParamId_;
    double armedSinceMs_ = 0.0;
    int faceTicks_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MacroCardComponent)
};
