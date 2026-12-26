// UndoGlideSurfacesSlidersMore.cpp -- registry fixtures for the sliders that are not a card's knob or fader or a
// mixer's fader: each one through its real host, undone with the real AppUndoManager and no refresh by hand, so a
// view that only hears of a restore later fails. Then the rules beyond the registry: the value is final at once, a
// press, a key or a live change ends the glide, and a sweep that no slider on a card, a mixer column or a mod matrix
// row snaps. docs/layout/undo-glide.md.
#include "../../Modules/Sampler/SamplerTestWavs.h"
#include "../Graph/ModDot/ModDotTestFixture.h"
#include "../Graph/ModuleComponent/PluginCanvas.h"
#include "../Timeline/AutomationLanes/AutomationLanesModulatorFixture.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/ComparatorModule.h"
#include "Modules/SamplerModule.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/ModDot/ModDotAmountBar.h"
#include "UI/Graph/ModMatrixComponent.h"
#include "UI/Graph/ModMatrixKeyboard.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerChrome.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerMapWindow.h"
#include "UI/Layout/KeyGlide/RestoreGlidingSlider.h"
#include "UI/ModuleViews/ThresholdControlComponent.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRow.h"
#include "UndoGlideSliderSurface.h"
#include <set>

namespace undo_glide_test {

namespace {

using cardbody_test::CardCanvas;

template <typename T>
T* findIn(juce::Component& root, const std::function<bool(T&)>& wanted = {}) {
    for (auto* child : root.getChildren()) {
        if (auto* found = dynamic_cast<T*>(child); found != nullptr && (!wanted || wanted(*found)))
            return found;
        if (auto* found = findIn<T>(*child, wanted))
            return found;
    }
    return nullptr;
}

/** A slider found once the fixture is built; a fixture whose views are rebuilt looks it up again. */
class HostedSurface : public SliderSurface {
public:
    bool undo() override { return history().undo(); }
    bool redo() override { return history().redo(); }

protected:
    virtual AppUndoManager& history() = 0;
    ForceSliderGlides forced_;
};

class ModMatrixSurface : public HostedSurface {
public:
    ModMatrixSurface() {
        matrix_ = std::make_unique<ModMatrixComponent>(fx_.engine, &fx_.undo, fx_.editor.get());
        matrix_->setSize(1000, 600);
        matrix_->setVisible(true); // a closed matrix builds no rows
        matrix_->updateRowsIfOpen();
    }
    void move() override { drag(0, 30); }
    juce::String readout() const override {
        auto* label = findIn<juce::Label>(*matrix_, [this](juce::Label& l) {
            return l.getParentComponent() == slider().getParentComponent() && l.getText().containsChar('.');
        });
        return label != nullptr ? label->getText() : juce::String();
    }

private:
    juce::Slider& slider() const override {
        return *findIn<juce::Slider>(
            *matrix_, [](juce::Slider& s) { return s.getComponentID() == synth::ui::modmatrix_ids::kAmount; });
    }
    AppUndoManager& history() override { return fx_.undo; }

    Fixture fx_;
    std::unique_ptr<ModMatrixComponent> matrix_;
};

/** The amount bar of the mod dot's own panel, which is only polled. */
class ModDotBarSurface : public HostedSurface {
public:
    ModDotBarSurface() { fx_.clickDot(); }
    void move() override { drag(0, 40); }
    juce::String readout() const override {
        auto* button = findIn<juce::TextButton>(*slider().getParentComponent());
        return button != nullptr ? button->getButtonText() : juce::String();
    }

private:
    juce::Slider& slider() const override {
        return *findIn<synth::ui::ModDotAmountBar>(*const_cast<Fixture&>(fx_).held);
    }
    AppUndoManager& history() override { return fx_.undo; }

    Fixture fx_;
};

class ThresholdSurface : public HostedSurface {
public:
    ThresholdSurface() {
        id_ = canvas_.add(std::make_unique<ComparatorModule>(), 0, 0);
        canvas_.editor.updateComponents();
    }
    void move() override { drag(0, 80); }

private:
    juce::Slider& slider() const override {
        auto& canvas = const_cast<CardCanvas&>(canvas_);
        return *findIn<ThresholdControlComponent>(*canvas.card(id_))->getSlider();
    }
    AppUndoManager& history() override { return canvas_.undo; }

    CardCanvas canvas_;
    cardbody_test::NodeID id_;
};

/** A knob of a hosted plugin's card: the plugin reports the restored value from its state load. */
class HostedKnobSurface : public HostedSurface {
public:
    void move() override { drag(-60); }

private:
    juce::Slider& slider() const override {
        auto& canvas = const_cast<hosted_card_test::PluginCanvas&>(canvas_);
        return *findIn<juce::Slider>(*canvas.card(canvas.pluginId),
                                     [](juce::Slider& s) { return s.getComponentID() == "hostedKnob:p0"; });
    }
    AppUndoManager& history() override { return canvas_.undo; }

    hosted_card_test::PluginCanvas canvas_;
};

/** The volume field of the sample map window, which otherwise follows an undo on its next poll. */
class SampleMapSurface : public HostedSurface {
public:
    SampleMapSurface() {
        id_ = canvas_.add(std::make_unique<SamplerModule>(), 0, 0);
        canvas_.editor.updateComponents();
        auto& sampler = *dynamic_cast<SamplerModule*>(canvas_.processor(id_));
        auto* mode = findParameterByID(&sampler, "playMode");
        mode->setValueNotifyingHost(mode->convertTo0to1((float)SamplerModule::kModeInstrument));
        const auto file = dir_.file("sine_C3.wav");
        sampler_test::writeWav(file, 4410, 1, 44100.0, [](int, int i) { return 0.4f * std::sin(0.05f * (float)i); });
        EXPECT_TRUE(sampler.loadInstrumentFromFiles({file.getFullPathName()}));
        canvas_.editor.updateComponents();
        synth::ui::test_hooks::samplerMapWindowHookForTest() = [this](auto view) { view_ = std::move(view); };
        dynamic_cast<synth::ui::SamplerChrome*>(canvas_.card(id_)->getInstrumentChrome())->getEditMapButton().onClick();
        synth::ui::test_hooks::samplerMapWindowHookForTest() = nullptr;
        view_->getBlocks().select(0);
        view_->poll();
    }
    void move() override { view_->getFields().getField(kField).setValue(-24.0, juce::sendNotificationSync); }

private:
    static constexpr auto kField = synth::ui::SamplerMapFields::Volume;
    juce::Slider& slider() const override { return view_->getFields().getField(kField); }
    AppUndoManager& history() override { return canvas_.undo; }

    sampler_test::TempDir dir_;
    CardCanvas canvas_;
    cardbody_test::NodeID id_;
    std::unique_ptr<synth::ui::SamplerMapView> view_;
};

/** The Hz bar of an LFO's row under an automation lane, in a real MainComponent. */
class ModulatorRateSurface : public HostedSurface {
public:
    ModulatorRateSurface() {
        scene_.addLfoFromLaneMenu();
        auto& sync = scene_.row()->getSyncToggle();
        sync.setToggleState(false, juce::dontSendNotification);
        sync.onClick();
    }
    void move() override {
        auto& rate = scene_.row()->getRateSlider();
        rate.setValue(rate.proportionOfLengthToValue(0.8), juce::sendNotificationSync);
    }
    juce::String readout() const override { return slider().getTextFromValue(synth::ui::drawnValueOf(slider())); }

private:
    juce::Slider& slider() const override { return const_cast<modulator_test::Scene&>(scene_).row()->getRateSlider(); }
    AppUndoManager& history() override { return scene_.undo(); }

    modulator_test::Scene scene_;
};

} // namespace

std::unique_ptr<SliderSurface> makeModMatrixAmount() { return std::make_unique<ModMatrixSurface>(); }
std::unique_ptr<SliderSurface> makeModDotAmountBar() { return std::make_unique<ModDotBarSurface>(); }
std::unique_ptr<SliderSurface> makeThresholdSlider() { return std::make_unique<ThresholdSurface>(); }
std::unique_ptr<SliderSurface> makeHostedPluginKnob() { return std::make_unique<HostedKnobSurface>(); }
std::unique_ptr<SliderSurface> makeSamplerMapField() { return std::make_unique<SampleMapSurface>(); }
std::unique_ptr<SliderSurface> makeModulatorRate() { return std::make_unique<ModulatorRateSurface>(); }

namespace {

struct Control {
    const char* name;
    std::unique_ptr<SliderSurface> (*make)();
};

const Control kControls[] = {
    {"mixer pan", makeMixerPan},
    {"mixer send level", makeMixerSendLevel},
    {"mod matrix amount", makeModMatrixAmount},
    {"mod dot amount bar", makeModDotAmountBar},
    {"threshold", makeThresholdSlider},
    {"hosted plugin knob", makeHostedPluginKnob},
    {"per-note smoothness", makePerNoteSmoothness},
    {"sample map field", makeSamplerMapField},
    {"modulator rate", makeModulatorRate},
};

/** Moves, undoes and returns with the glide held on its first frame. */
std::unique_ptr<SliderSurface> undone(const Control& control) {
    auto surface = control.make();
    surface->move();
    EXPECT_TRUE(surface->undo());
    return surface;
}

TEST(UndoGlideSliders, TheValueIsFinalAtOnceWhileTheSliderAndItsReadoutStillTravel) {
    for (const auto& control : kControls) {
        SCOPED_TRACE(control.name);
        auto surface = control.make();
        const double before = surface->value();
        const auto readoutBefore = surface->readout();
        surface->move();
        const double moved = surface->value();
        const double movedDrawn = surface->drawn();
        ASSERT_NE(moved, before);
        ASSERT_TRUE(surface->undo());
        EXPECT_NEAR(surface->value(), before, 1.0e-3);
        EXPECT_TRUE(surface->gliding());
        EXPECT_NEAR(surface->drawn(), movedDrawn, 0.5);
        if (readoutBefore.isNotEmpty()) {
            EXPECT_NE(surface->readout(), readoutBefore);
        }
    }
}

TEST(UndoGlideSliders, APressMidGlidePutsTheSliderAtItsValue) {
    for (const auto& control : kControls) {
        SCOPED_TRACE(control.name);
        auto surface = undone(control);
        ASSERT_TRUE(surface->gliding());
        auto& slider = surface->control();
        slider.mouseDown(cardbody_test::mouseAt(
            slider, slider.getLocalBounds().getCentre().toFloat(),
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier)));
        EXPECT_FALSE(surface->gliding());
        slider.mouseUp(cardbody_test::mouseAt(slider, slider.getLocalBounds().getCentre().toFloat(), {}));
    }
}

TEST(UndoGlideSliders, ALiveChangeIsNeverTweenedAndEndsARunningGlide) {
    for (const auto& control : kControls) {
        SCOPED_TRACE(control.name);
        auto surface = undone(control);
        ASSERT_TRUE(surface->gliding());
        auto& slider = surface->control();
        const double live = slider.proportionOfLengthToValue(0.31);
        slider.setValue(live, juce::dontSendNotification);
        EXPECT_FALSE(surface->gliding());
        EXPECT_NEAR(surface->drawn(), 100.0 * slider.valueToProportionOfLength(slider.getValue()), 1.0e-6);
    }
}

TEST(UndoGlideSliders, TheModDotBarTakesAKeyAtItsEndAsATouch) {
    auto surface = undone(kControls[3]);
    ASSERT_TRUE(surface->gliding());
    surface->control().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    EXPECT_FALSE(surface->gliding());
}

// ---- Sweep ----

// Sliders that take an undo at once, each with why. The sweep fails on an entry it no longer finds. Sliders outside
// what it builds that stay plain: the controller surface's cells (they show the hardware), the smoothness bar of a
// shape menu or flyout (a tool setting), the drum ideas, groove, randomise, metronome, preview and export-tail sliders
// (panel or app settings that are in no undo step) and the colour picker.
// The Drum Kit pad knobs glide on the pad panel's own tween (DrumKitPadGlideTests, the `Drum pad knob` entry).
const std::set<juce::String> kExempt = {"Drum Kit/Decay: Kick", "Drum Kit/Level: Kick", "Drum Kit/Start: Kick",
                                        "Drum Kit/Tune: Kick"};

struct Found {
    std::set<juce::String> plain;
    std::set<juce::String> exemptSeen;
    int sliders = 0;
};

void sweep(juce::Component& root, const juce::String& where, Found& found) {
    for (auto* child : root.getChildren()) {
        if (auto* slider = dynamic_cast<juce::Slider*>(child)) {
            ++found.sliders;
            const auto name =
                where + "/" + (slider->getComponentID().isNotEmpty() ? slider->getComponentID() : slider->getTitle());
            auto* gliding = dynamic_cast<synth::ui::RestoreGlidingSlider*>(slider);
            if (kExempt.count(name) != 0)
                found.exemptSeen.insert(name);
            else if (gliding == nullptr || gliding->valueGlide() == nullptr)
                found.plain.insert(name);
        }
        sweep(*child, where, found);
    }
}

TEST(UndoGlideSliders, NoSliderOnACardAMixerColumnOrAModMatrixRowSnaps) {
    Found found;
    for (const auto& type : cardbody_test::libraryTypes()) {
        cardbody_test::CardCanvas canvas;
        auto module = synth::AIStateMapper::createModule(type);
        if (module == nullptr)
            continue;
        const auto id = canvas.add(std::move(module), 0, 0);
        canvas.editor.updateComponents();
        if (auto* card = canvas.card(id))
            sweep(*card, type, found);
    }

    // A real mixer column with one send: the send fixture's own, which owns everything the column needs.
    const auto send = makeMixerSendLevel();
    juce::Component* column = &send->control();
    while (column->getParentComponent() != nullptr)
        column = column->getParentComponent();
    sweep(*column, "Mixer column", found);

    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor(engine, &undo);
    auto lfo = engine.getGraph().addNode(synth::AIStateMapper::createModule("LFO"));
    auto vca = engine.getGraph().addNode(synth::AIStateMapper::createModule("VCA"));
    engine.addModRouting(lfo->nodeID, 0, vca->nodeID, 1);
    ModMatrixComponent matrix(engine, &undo, &editor);
    matrix.setSize(1000, 600);
    const int before = found.sliders;
    matrix.setVisible(true);
    matrix.updateRowsIfOpen();
    sweep(matrix, "Mod matrix", found);
    EXPECT_GT(found.sliders, before) << "the matrix built no row";

    EXPECT_GT(found.sliders, 100);
    juce::String plain;
    for (const auto& name : found.plain)
        plain << "\n  " << name;
    EXPECT_TRUE(found.plain.empty()) << "no value glide (opt in, or add to kExempt with a reason):" << plain;
    EXPECT_EQ(found.exemptSeen, kExempt) << "a stale exempt entry";
}

} // namespace
} // namespace undo_glide_test
