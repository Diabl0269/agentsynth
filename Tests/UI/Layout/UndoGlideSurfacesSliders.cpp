// UndoGlideSurfacesSliders.cpp -- the registry fixtures for the controls that draw their own value travelling on a
// restore (RestoreGlidingSlider): a card's knob, a card's fader and a mixer column's fader. docs/layout/undo-glide.md.
#include "../Graph/CardBody/CardCanvas.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/FX/CompressorModule.h"
#include "Modules/FilterModule.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Layout/KeyGlide/RestoreGlidingSlider.h"
#include "UI/Layout/KeyGlide/SliderValueGlide.h"
#include "UI/Mixer/MixerFader.h"
#include "UndoGlideSurfaces.h"

namespace undo_glide_test {

namespace {

using cardbody_test::CardCanvas;

/** A slider as the restore glide draws it; the position is in hundredths of its travel. */
class SliderSurface : public Surface {
public:
    double drawn() const override { return 100.0 * synth::ui::drawnProportionOf(slider()); }
    bool gliding() const override { return synth::ui::isValueGliding(slider()); }
    void stepTo(double elapsedMs) override { glide().stepForTest(elapsedMs); }
    float alpha() const override { return glide().alpha(); }
    juce::Component* paintedComponent() override { return &slider(); }
    bool repaintsWholeComponent() const override { return true; }

protected:
    virtual juce::Slider& slider() const = 0;
    synth::ui::SliderValueGlide& glide() const {
        return *dynamic_cast<synth::ui::RestoreGlidingSlider&>(slider()).valueGlide();
    }
    void drag(int dy) {
        auto& s = slider();
        const auto centre = s.getLocalBounds().getCentre();
        const auto at = [&](int y) {
            return cardbody_test::mouseAt(s, (centre + juce::Point<int>(0, y)).toFloat(),
                                          juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier));
        };
        s.mouseDown(at(0));
        s.mouseDrag(at(dy));
        s.mouseUp(at(dy));
    }
};

/** A control of a card, dragged with the mouse as one undo step. */
class CardSliderSurface : public SliderSurface {
public:
    CardSliderSurface(std::unique_ptr<juce::AudioProcessor> module, const char* param)
        : param_(param) {
        id_ = canvas_.add(std::move(module), 0, 0);
        canvas_.editor.updateComponents();
        glide().forceAnimateForTest(true);
    }
    void move() override { drag(60); }
    bool undo() override { return canvas_.undo.undo(); }
    bool redo() override { return canvas_.undo.redo(); }

private:
    juce::Slider& slider() const override {
        auto& canvas = const_cast<CardCanvas&>(canvas_);
        return *dynamic_cast<juce::Slider*>(canvas.card(id_)->getCardBody()->findWidget(param_));
    }

    CardCanvas canvas_;
    cardbody_test::NodeID id_;
    juce::String param_;
};

/** A mixer column's fader, bound to a strip's gain; the gesture is the parameter's, as in MixerFaderTests. */
class MixerFaderSurface : public SliderSurface {
public:
    MixerFaderSurface() {
        auto node = engine_.getGraph().addNode(std::make_unique<ChannelStripModule>());
        for (auto* param : node->getProcessor()->getParameters())
            if (auto* f = dynamic_cast<juce::AudioParameterFloat*>(param); f != nullptr && f->paramID == "gain")
                gain_ = f;
        fader_.setSize(40, 240);
        fader_.bind(engine_.getGraph(), undo_, *gain_);
        glide().forceAnimateForTest(true);
    }
    void move() override {
        gain_->beginChangeGesture();
        gain_->setValueNotifyingHost(gain_->convertTo0to1(-20.0f));
        gain_->endChangeGesture();
    }
    bool undo() override { return undo_.undo(); }
    bool redo() override { return undo_.redo(); }

private:
    juce::Slider& slider() const override { return fader_.getSlider(); }

    AudioEngine engine_{AudioEngine::HostMode::Hosted};
    AppUndoManager undo_;
    juce::AudioParameterFloat* gain_ = nullptr;
    synth::ui::MixerFader fader_;
};

} // namespace

std::unique_ptr<Surface> makeCardKnob() {
    return std::make_unique<CardSliderSurface>(std::make_unique<FilterModule>(), "cutoff");
}
std::unique_ptr<Surface> makeCardFader() {
    return std::make_unique<CardSliderSurface>(std::make_unique<CompressorModule>(), "threshold");
}
std::unique_ptr<Surface> makeMixerFader() { return std::make_unique<MixerFaderSurface>(); }

} // namespace undo_glide_test
