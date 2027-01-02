// Concern: the bar above the timeline: where each control sits, when the captions drop, which controls fold into the
// More button on a narrow bar and what each of them offers in its menu (docs/timeline/transport.md#a-narrow-bar-folds),
// and which controls the top bar's key ring (synth::ui::KeyRing) stops on.
#include "UI/Layout/KeyRing.h"
#include "UI/Layout/MenuSwitchRow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/EditToolStrip.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TransportReadout.h"
#include "UI/Timeline/TransportRowFold.h"

namespace synth::ui {

namespace {
constexpr int kBarEdge = 4;
constexpr int kButtonGap = 4;
constexpr int kGroupGap = 12;
constexpr int kSnapComboWidth = 90;

// The combo's narrowest: the width at which its longest value still reads whole.
int snapComboLeastWidth(juce::ComboBox& combo) {
    return juce::jmin(kSnapComboWidth, synth::theme::AppLookAndFeel::comboBoxWidthToFitItems(combo));
}

// A click on the button, whether or not it is on screen.
void press(juce::Button& button) {
    if (button.onClick)
        button.onClick();
}

// An on/off control in the menu is a switch row, as every on/off in a menu is; picking the row flips it too.
void addSwitch(juce::PopupMenu& menu, const juce::String& name, juce::Button& button) {
    static int id = 100000; // apart from addFoldedAction's ids
    MenuSwitch control;
    control.read = [&button] {
        MenuSwitchState state;
        state.on = button.getToggleState();
        return state;
    };
    control.flip = [&button](bool) { press(button); };
    control.tooltip = button.getTooltip();
    addMenuSwitchRow(menu, ++id, name, false, std::move(control), [&button] { press(button); });
}
} // namespace

// The controls that may fold, in the order they give way: what is only read first, then what has a key of its own or is
// set once, the tools and the take buttons last. Play, the tempo, the time signature, the side pane and Dock back never
// fold.
void TimelinePanelComponent::initTransportFold() {
    fold_ = std::make_unique<TransportRowFold>(*this);
    fold_->onFrame = [this] { layoutTransportRow(); };
    auto& bar = transportBar_;
    bar.foldPresence = [this](const juce::Component& c) { return fold_->getPresence(c); };
    bar.isFolded = [this](const juce::Component& c) { return fold_->isFolded(c); };
    bar.foldedAnchor = [this]() -> juce::Component* { return &fold_->getMoreButton(); };

    const auto add = [this](juce::Component& component, std::function<int()> width,
                            std::function<void(juce::PopupMenu&)> menu) {
        fold_->add({&component, std::move(width), std::move(menu)});
    };
    const auto barWidth = [this](juce::Component& c) { return [this, &c] { return transportBar_.getFoldWidth(c); }; };

    add(bar.getReadout(), barWidth(bar.getReadout()), [this](juce::PopupMenu& m) {
        addFoldedAction(m, "Position " + transportBar_.getReadoutTextForTest().replace("\n", "  "),
                        [this] { transportBar_.cycleTimeDisplayMode(); });
    });
    add(bar.getTapButton(), barWidth(bar.getTapButton()),
        [this](juce::PopupMenu& m) { addFoldedAction(m, "Tap Tempo", [this] { transportBar_.tapTempo(); }); });
    add(bar.getSongKeyField(), barWidth(bar.getSongKeyField()), [this](juce::PopupMenu& m) {
        addFoldedAction(
            m, "Song Key: " + transportBar_.getSongKeyField().getText() + juce::String::fromUTF8("\xe2\x80\xa6"),
            [this] { transportBar_.getSongKeyField().openPicker(); });
    });
    add(bar.getReturnToStartButton(), barWidth(bar.getReturnToStartButton()), [this](juce::PopupMenu& m) {
        addFoldedAction(m, "Return to Start", [this] { press(transportBar_.getReturnToStartButton()); });
    });
    add(
        *clipSizingButton_, [this] { return clipSizingButton_->getFixedWidth() + kGroupGap; },
        [this](juce::PopupMenu& m) {
            juce::PopupMenu modes;
            for (auto mode :
                 {synth::ClipSizingMode::Trim, synth::ClipSizingMode::CarryContents, synth::ClipSizingMode::Stretch})
                addFoldedAction(
                    modes, ClipSizingButton::captionFor(mode), [this, mode] { clipSizingButton_->choose(mode); }, true,
                    clipSizingButton_->getMode() == mode);
            m.addSubMenu("Clip Sizing", modes);
        });
    add(followPlayheadButton_, barWidth(followPlayheadButton_), [this](juce::PopupMenu& m) {
        addSwitch(m, "Follow Playhead", followPlayheadButton_);
        juce::PopupMenu modes;
        addFoldedAction(
            modes, "Page", [this] { setFollowMode(FollowMode::Page); }, true, follow_.mode == FollowMode::Page);
        addFoldedAction(
            modes, "Smooth", [this] { setFollowMode(FollowMode::Smooth); }, true, follow_.mode == FollowMode::Smooth);
        m.addSubMenu("Follow Mode", modes);
    });
    add(bar.getMetronomeButton(), barWidth(bar.getMetronomeButton()), [this](juce::PopupMenu& m) {
        addSwitch(m, "Metronome", transportBar_.getMetronomeButton());
        addFoldedAction(m, juce::String::fromUTF8("Metronome Options\xe2\x80\xa6"),
                        [this] { transportBar_.openMetronomeOptions(); });
    });
    add(
        snapToggleButton_,
        [this] {
            const auto caption = toolbarLabelsShown_ && barCaptionsFit() ? snapToggleButton_.getName() : juce::String();
            return snapToggleButton_.getPreferredWidthFor(caption) + kButtonGap;
        },
        [this](juce::PopupMenu& m) { addSwitch(m, "Snap", snapToggleButton_); });
    add(
        snapCombo_, [this] { return snapComboLeastWidth(snapCombo_) + kButtonGap; },
        [this](juce::PopupMenu& m) {
            juce::PopupMenu values;
            for (int i = 0; i < snapCombo_.getNumItems(); ++i)
                addFoldedAction(
                    values, snapCombo_.getItemText(i),
                    [this, id = snapCombo_.getItemId(i)] { snapCombo_.setSelectedId(id); }, true,
                    snapCombo_.getSelectedId() == snapCombo_.getItemId(i));
            m.addSubMenu("Snap Value", values);
        });
    add(
        *toolStrip_, [] { return EditToolStrip::kWidth + kGroupGap; },
        [this](juce::PopupMenu& m) {
            juce::PopupMenu tools;
            for (auto tool : kAllEditTools)
                addFoldedAction(
                    tools, juce::String(editToolName(tool)) + " Tool", [this, tool] { setActiveTool(tool); }, true,
                    activeTool_ == tool);
            m.addSubMenu("Tool", tools);
        });
    add(bar.getPunchButton(), barWidth(bar.getPunchButton()),
        [this](juce::PopupMenu& m) { addSwitch(m, "Punch In/Out", transportBar_.getPunchButton()); });
    add(bar.getLoopButton(), barWidth(bar.getLoopButton()),
        [this](juce::PopupMenu& m) { addSwitch(m, "Loop", transportBar_.getLoopButton()); });
    add(bar.getRecordButton(), barWidth(bar.getRecordButton()),
        [this](juce::PopupMenu& m) { addSwitch(m, "Record", transportBar_.getRecordButton()); });
}

// The Add Track, Snap and clip sizing buttons share the "Show button labels" preference with the top bar. The names
// stay their screen-reader titles either way; icon-only, the tooltips carry them.
void TimelinePanelComponent::setToolbarLabelsShown(bool shown) {
    addTrackButton_.setLayout(ToolbarButtonLayout::Inline);
    addTrackButton_.setContentCentred(true);
    addTrackButton_.setLabel(addTrackButton_.getName(), shown);
    snapToggleButton_.setLayout(ToolbarButtonLayout::Inline);
    toolbarLabelsShown_ = shown;
    showBarCaptions(shown && barCaptionsFit());
    layoutTransportRow();
}

// A bar too narrow for every control with its captions drops the captions before it folds a control.
bool TimelinePanelComponent::barCaptionsFit() const {
    const auto* dockBack = dynamic_cast<const ToolbarButton*>(dockBack_);
    int needed = sidePaneButton_.getPreferredWidth() + kGroupGap + transportBar_.getFixedWidth() +
                 (dockBack != nullptr ? dockBack->getPreferredWidth() + kGroupGap : 0);
    needed += clipSizingButton_->getWidestCaptionWidth() + kGroupGap +
              snapToggleButton_.getPreferredWidthFor(snapToggleButton_.getName()) + kButtonGap + kSnapComboWidth +
              kButtonGap + EditToolStrip::kWidth + kGroupGap;
    for (const juce::Component* c : transportBar_.getFoldableControls())
        needed += transportBar_.getFoldWidth(*c);
    return transportBarBounds_.isEmpty() || transportBarBounds_.getWidth() >= needed;
}

void TimelinePanelComponent::showBarCaptions(bool shown) {
    snapToggleButton_.setLabel(snapToggleButton_.getName(), shown);
    clipSizingButton_->setCaptionShown(shown);
}

// Its own step so the transport row can be re-laid out without laying out the whole panel.
void TimelinePanelComponent::layoutTransportRow() {
    // The constructor labels the buttons before the controls that fold are listed, and a panel with no size yet
    // has nothing to fold.
    if (fold_ == nullptr || transportBarBounds_.isEmpty())
        return;
    // Groups from the left: the side pane, then the transport bar (playback buttons, tempo, key, readout). From the
    // right: dock back, More, then how the next edit behaves (clip sizing, Snap and its value), then the tools in
    // EditTool order (1, 2, 3, 4, 5, 7, 8). The transport bar takes what is left. A chip may be as tall as the bar:
    // it paints its 24 px in the middle.
    if (const bool shown = toolbarLabelsShown_ && barCaptionsFit(); shown != clipSizingButton_->isCaptionShown())
        showBarCaptions(shown);
    auto row = transportBarBounds_.reduced(kBarEdge, 0);
    const int comboHeight = (int)neutralChipSpec(ToolbarButtonLayout::Inline).height;
    sidePaneButton_.setBounds(row.removeFromLeft(sidePaneButton_.getPreferredWidth()));
    row.removeFromLeft(kGroupGap);
    if (dockBack_ != nullptr) {
        auto* chip = dynamic_cast<ToolbarButton*>(dockBack_);
        if (chip != nullptr)
            chip->setLayout(ToolbarButtonLayout::Inline);
        dockBack_->setBounds(row.removeFromRight(chip != nullptr ? chip->getPreferredWidth() : row.getHeight()));
        row.removeFromRight(kGroupGap);
    }

    auto* ringed = topBarKeys_->isActive() ? topBarKeys_->getRingedStop() : nullptr;
    const int barFixed = transportBar_.getFixedWidth() - 2 * kBarEdge; // the bar's own padding is taken back below
    const int room = juce::jmax(0, row.getWidth() - barFixed);
    fold_->update(room);

    // Whole or not at all: below even the controls that never fold, what no longer fits goes with everything left of
    // it.
    const auto takeRight = [&row](int width, int gap) {
        // Under a pixel left of a folding control is nothing to place, not a control too wide for the row.
        if (width <= 0)
            return juce::Rectangle<int>();
        const auto slot = row.removeFromRight(row.getWidth() >= width ? width : 0);
        row.removeFromRight(slot.isEmpty() ? row.getWidth() : gap);
        return slot;
    };
    // Each control takes its present part of its width and gap (all of it at rest, none once it has folded away).
    const auto place = [this, &takeRight](juce::Component& c, int width, int gap, float p) {
        if (p <= 0.0f) {
            placeInFoldSlot(c, {}, width, 0.0f);
            return;
        }
        const auto slot = takeRight(foldPart(width, p), foldPart(gap, p));
        placeInFoldSlot(c, slot, width, p);
    };
    const int rowWidth = row.getWidth();
    const float more = fold_->getMorePresence();
    const int moreWidth = fold_->getMoreWidth() - kButtonGap;
    if (more > 0.0f) {
        const auto slot = takeRight(foldPart(moreWidth, more), foldPart(kButtonGap, more));
        placeInFoldSlot(fold_->getMoreButton(), slot.withSizeKeepingCentre(slot.getWidth(), comboHeight), moreWidth,
                        more);
    } else {
        placeInFoldSlot(fold_->getMoreButton(), {}, 0, 0.0f);
    }
    const float combo = fold_->getPresence(snapCombo_);
    if (combo > 0.0f) {
        // The value takes its full width when the row has it to spare, else down to where it still reads whole.
        const int least = snapComboLeastWidth(snapCombo_);
        int width = least;
        if (!fold_->isFolded(snapCombo_)) {
            int used = barFixed + foldPart(fold_->getMoreWidth(), more);
            for (juce::Component* c : transportBar_.getFoldableControls())
                used += foldPart(transportBar_.getFoldWidth(*c), fold_->getPresence(*c));
            const int others =
                foldPart(least + kButtonGap, combo) +
                foldPart(snapToggleButton_.getEasedWidth() + kButtonGap, fold_->getPresence(snapToggleButton_)) +
                foldPart(clipSizingButton_->getSlidingWidth() + kGroupGap, fold_->getPresence(*clipSizingButton_)) +
                foldPart(EditToolStrip::kWidth + kGroupGap, fold_->getPresence(*toolStrip_));
            width = least + juce::jlimit(0, kSnapComboWidth - least, rowWidth - used - others);
        }
        const auto slot = takeRight(foldPart(width, combo), foldPart(kButtonGap, combo));
        placeInFoldSlot(snapCombo_, slot.withSizeKeepingCentre(slot.getWidth(), comboHeight), width, combo);
    } else {
        placeInFoldSlot(snapCombo_, {}, 0, 0.0f);
    }
    place(snapToggleButton_, snapToggleButton_.getEasedWidth(), kButtonGap, fold_->getPresence(snapToggleButton_));
    place(*clipSizingButton_, clipSizingButton_->getSlidingWidth(), kGroupGap, fold_->getPresence(*clipSizingButton_));
    place(*toolStrip_, EditToolStrip::kWidth, kGroupGap, fold_->getPresence(*toolStrip_));
    transportBar_.setBounds(row.isEmpty() ? row : row.expanded(kBarEdge, 0));
    transportBar_.resized(); // what folds can change without the bar's width changing

    // The key ring never stays on a control that has gone: it moves to the button that now holds it.
    if (ringed != nullptr && fold_->isFolded(*ringed))
        topBarKeys_->enterAt(fold_->getMoreButton());
}

void TimelinePanelComponent::focusLost(FocusChangeType) { topBarKeys_->leave(); }

std::unique_ptr<juce::AccessibilityHandler> TimelinePanelComponent::createAccessibilityHandler() {
    return topBarKeys_->createAccessibilityHandler();
}

// The Focus Transport Bar key: the ring starts on Play, the control a keyboard user most often wants there. The root
// takes focus first, as after Cmd+Shift+T, so the ring's keys arrive here; headless (record mode) the grab is skipped.
bool TimelinePanelComponent::focusTransportBar() {
    if (!recordFocusForTest_)
        grabKeyboardFocus();
    return topBarKeys_->enterAt(transportBar_.getPlayStopButton());
}

// Return on the ringed tempo field is a tap (the ring's Space still opens it for typing, as a double-click does).
bool TimelinePanelComponent::handleTempoTapKey(const juce::KeyPress& key) {
    if (key != juce::KeyPress(juce::KeyPress::returnKey) || !topBarKeys_->isActive() ||
        topBarKeys_->getRingedStop() != &transportBar_.getBpmLabel())
        return false;
    transportBar_.tapTempoFromKey(key.getKeyCode());
    return true;
}

// Every control of the top bar. Add Track is not here: it is the first stop of the track column below, reached with
// Down.
std::vector<juce::Component*> TimelinePanelComponent::topBarStops() {
    std::vector<juce::Component*> stops{
        &sidePaneButton_, clipSizingButton_.get(), &snapToggleButton_, &snapCombo_, &followPlayheadButton_,
        dockBack_,        &fold_->getMoreButton()};
    for (auto tool : kAllEditTools)
        stops.push_back(getToolButton(tool));
    stops.insert(stops.end(),
                 {&transportBar_.getReturnToStartButton(), &transportBar_.getPlayStopButton(),
                  &transportBar_.getRecordButton(), &transportBar_.getLoopButton(), &transportBar_.getPunchButton(),
                  &transportBar_.getMetronomeButton(), &transportBar_.getBpmLabel(), &transportBar_.getTapButton(),
                  &transportBar_.getTimeSigLabel(), &transportBar_.getSongKeyField(), &transportBar_.getReadout()});
    return stops;
}

} // namespace synth::ui
