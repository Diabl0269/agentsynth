// ModuleComponentShapedRing.cpp -- what a card draws over its picture at its jacks: the ring round an output with a
// bent curve (ShapedOutputRing) and the keyboard focus ring round the jack that holds the keys. Both are the card's
// live layer, never in its picture, so a fade or a focus change re-rasters nothing.
// docs/layout/cables.md#shaped-outputs, docs/development/accessibility.md#module-cards.

#include "ModuleComponent.h"
#include "ModuleComponentInternal.h"
#include "ShapedOutputRing.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ZoomFrozenCachedImage.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

using namespace detail;

namespace {
// The focus ring's centre line: it stands off the shaped ring (centre line 7.5) and the dot (radius 5).
constexpr float kJackFocusRadius = 10.0f;
} // namespace

// A ring frame repaints the jack's neighbourhood in the live layer; the jack is wherever the card draws it now.
synth::ui::ShapedOutputRing& ModuleComponent::getShapedRing() const {
    if (shapedRing_ != nullptr)
        return *shapedRing_;
    auto* self = const_cast<ModuleComponent*>(this);
    shapedRing_ = std::make_unique<synth::ui::ShapedOutputRing>(*self);
    shapedRing_->jackArea = [self](int channel) {
        return juce::Rectangle<int>(24, 24).withCentre(self->getPortCenter(channel, false));
    };
    shapedRing_->repaintLive = [self](juce::Rectangle<int> area) {
        if (self->rasterCache != nullptr)
            self->rasterCache->repaintLive(area);
        else
            self->repaint(area);
    };
    return *shapedRing_;
}

void ModuleComponent::setShapedOutputs(const std::map<int, synth::ui::ShapedOutput>& now, bool enabled) {
    if (paintsOutputRings())
        getShapedRing().set(now, enabled);
}

// A docked macro-port widget has jacks but no curves of its own to show.
bool ModuleComponent::paintsOutputRings() const { return module != nullptr && !isMacroPortType(getType(module)); }

bool ModuleComponent::hasJackMarks() const {
    if (shapedRing_ != nullptr && shapedRing_->drawsAnything())
        return true;
    for (auto* jack : portAccessibles_)
        if (synth::ui::showsFocusRing(*jack))
            return true;
    return false;
}

void ModuleComponent::paintJackMarks(juce::Graphics& g) {
    if (shapedRing_ != nullptr && shapedRing_->drawsAnything()) {
        const auto& colours = synth::theme::themeOf(*this).colors;
        shapedRing_->paint(g, colours.textPrimary,
                           [this](int channel) { return getPortCenter(channel, false).toFloat(); });
    }
    for (auto* jack : portAccessibles_)
        if (synth::ui::showsFocusRing(*jack)) {
            const auto side = (kJackFocusRadius + 0.8f) * 2.0f;
            synth::ui::paintFocusRingAlways(
                g, juce::Rectangle<float>(side, side).withCentre(jack->getBounds().toFloat().getCentre()), *this,
                kJackFocusRadius);
        }
}

// The hover text of an output jack with a ring: how many cables are shaped, or that the knob's curve bends them all.
juce::String ModuleComponent::shapedTooltipAtPointer() {
    if (!paintsOutputRings() || shapedRing_ == nullptr || !shapedRing_->drawsAnything())
        return {};
    const auto port = getPortForPoint(synth::ui::pointerIn(*this));
    if (!port.has_value() || port->isInput || port->isMidi)
        return {};
    return shapedRing_->tooltipFor(port->index);
}
