// Concern: the short track header (docs/timeline/tracks.md#short-rows-use-one-row): when a row takes the one-row
// layout, which controls it hides there and how they leave the Tab order, the Unbound warning mark, and the header
// menu's items for what is hidden. The rectangles themselves are TimelineTrackHeaderComponentLayout.cpp's.
#include "TimelineTrackHeaderCompact.h"
#include "TimelineTrackHeaderComponent.h"
#include "TimelineTrackHeaderInternal.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TrackFreezeButton.h"
#include "UI/Timeline/TrackRoutingMenus.h"
#include "UI/Timeline/TrackTakesButton.h"

namespace synth::ui {

namespace detail {

UnboundMark::UnboundMark() {
    setComponentID("trackUnboundMark");
    setVisible(false);
}

// A warning triangle with its exclamation mark, sized to whatever height the row leaves.
void UnboundMark::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto bounds = getLocalBounds().toFloat();
    if (highlighted || down) {
        g.setColour(colors.textPrimary.withAlpha(down ? 0.18f : 0.1f));
        g.fillRoundedRectangle(bounds, 3.0f);
    }
    const float side = juce::jmin(bounds.getWidth(), bounds.getHeight()) - 3.0f;
    const auto area = juce::Rectangle<float>(side, side).withCentre(bounds.getCentre());
    juce::Path triangle;
    triangle.addTriangle(area.getCentreX(), area.getY(), area.getRight(), area.getBottom(), area.getX(),
                         area.getBottom());
    g.setColour(colors.warning);
    g.fillPath(triangle);
    g.setColour(colors.bg0);
    g.fillRect(juce::Rectangle<float>(1.6f, side * 0.34f).withCentre({area.getCentreX(), area.getY() + side * 0.52f}));
    g.fillEllipse(juce::Rectangle<float>(1.8f, 1.8f).withCentre({area.getCentreX(), area.getBottom() - 2.0f}));
    synth::ui::paintFocusRing(g, bounds, *this, 3.0f);
}

} // namespace detail

void TimelineTrackHeaderComponent::initCompact() {
    compact_ = std::make_unique<detail::HeaderCompact>();
    compact_->proxy.setInterceptsMouseClicks(false, false);
    addChildComponent(compact_->proxy);
    addChildComponent(compact_->mark);
    compact_->mark.setTriggeredByPopupMenuClicks(true);
    compact_->mark.onClick = [this] { handleChipClick(true); };
    compact_->fade.onFrame = [this] { resized(); };
    compact_->badgeProxy.setInterceptsMouseClicks(false, false);
    addChildComponent(compact_->badgeProxy);
    compact_->badgeFade.onFrame = [this] { resized(); };
}

bool TimelineTrackHeaderComponent::isCompact() const { return compact_->fade.isShown(); }

juce::Button& TimelineTrackHeaderComponent::getUnboundMark() noexcept { return compact_->mark; }

juce::Component& TimelineTrackHeaderComponent::bindingAnchor() {
    if (bindingChip_.isVisible() && !isCompact())
        return bindingChip_;
    return compact_->mark.isVisible() ? static_cast<juce::Component&>(compact_->mark) : *this;
}

// The row's height picks the layout. A row fading with its folder, or held by a drag, keeps the layout it has: its
// height is on the way somewhere else.
float TimelineTrackHeaderComponent::updateCompact() {
    auto& state = *compact_;
    if (getHeight() > 0 && (getAlpha() >= 1.0f || !state.decided)) {
        const bool shortRow = getHeight() < kTwoRowMinHeight;
        const bool first = !state.decided;
        state.decided = true;
        if (shortRow != state.fade.isShown()) {
            if (shortRow)
                takeKeysFromHiddenControls();
            if (first || synth::ui::prefersReducedMotion())
                state.fade.snapTo(shortRow);
            else
                state.fade.setShown(shortRow);
        }
    }
    return state.fade.progress();
}

// A control about to be hidden hands the keys to its row.
void TimelineTrackHeaderComponent::takeKeysFromHiddenControls() {
    for (juce::Component* hidden :
         {static_cast<juce::Component*>(&bindingChip_), static_cast<juce::Component*>(&channelChip_),
          static_cast<juce::Component*>(&voiceToggle_), static_cast<juce::Component*>(&drumButton_),
          static_cast<juce::Component*>(freezeButton_.get()), static_cast<juce::Component*>(&showModuleButton_)})
        if (hidden->hasKeyboardFocus(true)) {
            grabKeyboardFocus();
            return;
        }
}

// The one place the bottom-row controls' visibility is decided: what the track has, faded by how short the row is.
void TimelineTrackHeaderComponent::applyCompactVisibility(float progress) {
    auto& state = *compact_;
    const bool shortRow = state.fade.isShown();
    const auto apply = [&](juce::Component& control, bool wanted, const synth::ui::FadeVisibility* own) {
        auto saved = std::find_if(state.wantsFocus.begin(), state.wantsFocus.end(),
                                  [&](const auto& entry) { return entry.first == &control; });
        if (saved == state.wantsFocus.end())
            saved = state.wantsFocus.insert(saved, {&control, control.getWantsKeyboardFocus()});
        const bool fading = own != nullptr && own->isFading();
        control.setWantsKeyboardFocus(saved->second && !shortRow);
        if (!fading)
            control.setInterceptsMouseClicks(!shortRow, !shortRow);
        if (progress >= 1.0f) {
            control.setVisible(false);
            return;
        }
        if (!fading)
            control.setVisible(wanted);
        control.setAlpha((fading ? own->progress() : 1.0f) * (1.0f - progress));
    };
    apply(bindingChip_, state.binding, &bindingChipFade_);
    apply(channelChip_, state.channel, &channelChipFade_);
    apply(voiceToggle_, state.voice, &voiceToggleFade_);
    apply(drumButton_, state.drum, &drumButtonFade_);
    apply(*freezeButton_, state.freeze, nullptr);
    apply(showModuleButton_, state.show, nullptr);

    const bool marked = chipWarning_ && state.binding && progress > 0.0f;
    state.mark.setVisible(marked);
    state.mark.setAlpha(progress);
    state.mark.setWantsKeyboardFocus(shortRow);
}

// Records whether the track has a control with its own fade; the fade only runs while the row shows such controls.
void TimelineTrackHeaderComponent::setBottomControl(bool& wanted, synth::ui::FadeVisibility& fade, bool shown) {
    if (wanted == shown)
        return;
    wanted = shown;
    if (!isCompact()) {
        if (arriving_)
            fade.snapTo(shown);
        else
            fade.setShown(shown);
    }
    resized();
}

// Everything a short row hides is reachable from the row's menu, at every height.
void TimelineTrackHeaderComponent::addHiddenControlItems(juce::PopupMenu& menu) const {
    const auto& state = *compact_;
    const auto* t = track();
    if (t == nullptr)
        return;
    const auto add = [&menu](int id, const juce::String& text, const juce::String& shortcut, bool ticked = false) {
        juce::PopupMenu::Item item(text);
        item.itemID = id;
        item.shortcutKeyDescription = shortcut;
        item.isTicked = ticked;
        menu.addItem(std::move(item));
    };
    if (state.binding && host_ != nullptr)
        menu.addSubMenu("Track Input", buildTrackBindingMenu(collectBindingOptions(), t->bindingUuid,
                                                             t->kind == synth::TrackKind::Midi));
    if (state.channel && linkSurface() != nullptr)
        add(kShowChannelMenuId, "Show Channel in Mixer", {});
    if (state.voice && host_ != nullptr)
        add(kPolyVoicesMenuId, "Poly Voices",
            bindingText("trackHeaderTogglePoly", juce::KeyPress('p', juce::ModifierKeys::noModifiers, 0)),
            host_->getTrackPolyState(trackId_) == TrackPolyState::poly);
    if (state.drum)
        add(kDrumMachineMenuId, "Open Drum Machine", {});
    if (state.show && host_ != nullptr)
        add(kShowModuleMenuId, "Show Module",
            bindingText("timelineShowFocusedTrackModule", juce::KeyPress('e', juce::ModifierKeys::ctrlModifier, 0)));
    if (takesButton_ != nullptr && takesButton_->isVisible())
        add(kTakesMenuId, takesButton_->getToggleState() ? "Hide Takes" : "Show Takes",
            bindingText("timelineToggleTakeLanes", juce::KeyPress('l', juce::ModifierKeys::ctrlModifier, 0)));
}

bool TimelineTrackHeaderComponent::applyHiddenControlChoice(int menuId) {
    if (menuId >= 1 && menuId <= kMidiDestinationsMenuId) {
        applyBindingMenuChoice(menuId);
    } else if (menuId == kShowChannelMenuId) {
        if (auto* link = linkSurface())
            link->revealChannelForTrack(trackId_);
    } else if (menuId == kPolyVoicesMenuId) {
        voiceToggle_.press();
    } else if (menuId == kDrumMachineMenuId) {
        if (onDrumMachineRequested)
            onDrumMachineRequested(trackId_);
    } else if (menuId == kShowModuleMenuId) {
        if (host_ != nullptr)
            host_->showTrackModule(trackId_);
    } else if (menuId == kTakesMenuId) {
        if (takesButton_ != nullptr && takesButton_->onClick)
            takesButton_->onClick();
    } else {
        return false;
    }
    return true;
}

} // namespace synth::ui
