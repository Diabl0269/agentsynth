#pragma once
#include <algorithm>

#include "EQBandStrip.h"
#include "EQCompare/EQCompare.h"
#include "EQCurveComponent.h"
#include "EQDotMetrics.h"
#include "EQHintLine.h"
#include "EQSuggest/EQSuggest.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/PointEditing/PointZoomBar.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

class EQWindow;

namespace synth::ui::test_hooks {
/** When set, opening hands the editor to this instead of creating a window (which cannot open on a headless runner). */
inline std::function<void(std::unique_ptr<EQWindow>)>& eqWindowHookForTest() {
    static std::function<void(std::unique_ptr<EQWindow>)> hook;
    return hook;
}
} // namespace synth::ui::test_hooks

/** The body of the "All EQs" window (AllEqs/AllEqsHost.h) for one Parametric EQ; another EQ gets another body.
 *
 *  The module card's inline curve is necessarily small; this hosts a second EQCurveComponent on
 *  the same module so the same points can be edited at a comfortable size. Both views read the
 *  module's parameters and write through the same setters, so they stay in sync automatically —
 *  each one's 30 Hz timer picks the other's edits up on the next tick.
 *
 *  It holds the module by reference: whoever shows it destroys it before the module goes.
 *
 *  Layout: the curve, the hint line (EQHintLine) and the band strip (EQBandStrip, whose selected chip holds the band's
 *  power and headphones buttons and opens its type menu). The spectrum toggle and Suggest are the window's toolbar's
 *  (bindControls); Compare's list opens from the edit line above the body.
 *
 *  Keyboard: Tab visits the curve (which edits with the keys listed on EQCurveComponent, S solos and Escape ends a
 *  solo first), the clash labels of a comparison, the All keys link and the band chips (the selected one's power and
 *  headphones); Escape stops a Suggest or drops its suggestion, else it closes the window. A solo the window's curve
 *  started ends when the window closes. A press on the window's empty area (not on the curve, a chip, a button or a
 *  knob) ends a group selection (one band stays picked).
 */
class EQWindow : public juce::Component {
public:
    explicit EQWindow(ParametricEQModule& eq) {
        curve = std::make_unique<EQCurveComponent>(eq);
        curve->setComponentID("eqWindowCurve");
        curve->setScalesWithWindow();
        curve->setZoomEnabled(true);
        curve->deselectOnPressOutside(*this); // a press on the window's empty area ends the selection
        addAndMakeVisible(*curve);
        zoomBar = std::make_unique<synth::ui::PointZoomBar>();
        zoomBar->attachTo(*curve->getZoomView());
        addAndMakeVisible(*zoomBar);

        strip = std::make_unique<synth::ui::EQBandStrip>(*curve);
        strip->setComponentID("eqWindowStrip");
        strip->onPreferredHeightChanged = [this] { resized(); };
        addAndMakeVisible(*strip);

        hint = std::make_unique<synth::ui::EQHintLine>(*curve);
        addAndMakeVisible(*hint);

        setSize(kDefaultWidth, kDefaultHeight);
    }

    ~EQWindow() override { unbindControls(); }

    void resized() override {
        auto area = getLocalBounds().reduced(kPad, 0).withTrimmedTop(kTopPad).withTrimmedBottom(kPad);
        // The hint line and the chips are laid out at their own size and magnified as a whole (textScaleFor).
        const float scale = textScaleFor(getLocalBounds());
        const auto scaled = [scale](int length) { return juce::roundToInt((float)length * scale); };
        const auto unscaled = [scale](int length) { return juce::roundToInt((float)length / scale); };
        const auto magnify = [scale](juce::Component& part, juce::Point<int> pivot) {
            part.setTransform(juce::AffineTransform::scale(scale, scale, (float)pivot.x, (float)pivot.y));
        };
        const int stripHeight =
            std::min(scaled(strip->heightForWidth(unscaled(area.getWidth()))), area.getHeight() / 3);
        const auto rows = area.removeFromBottom(stripHeight);
        magnify(*strip, rows.getPosition());
        strip->setRowsBounds(rows.withSize(unscaled(rows.getWidth()), unscaled(rows.getHeight())));
        area.removeFromBottom(scaled(kHintGap));
        const auto line = area.removeFromBottom(scaled(synth::ui::EQHintLine::kHeight));
        magnify(*hint, line.getPosition());
        hint->setBounds(line.withSize(unscaled(line.getWidth()), synth::ui::EQHintLine::kHeight));
        area.removeFromBottom(kZoomBarRoom); // the zoom bar stays app size
        curve->setBounds(area);
        zoomBar->placeUnder(area);
        if (compare != nullptr)
            compare->layOut();
    }

    /** Compares with the tracks of `source`'s project and lets Suggest listen to the EQ whose node uuid is `eqUuid`.
     *  `ticks`, when given, holds the ticked tracks, so they outlive this. */
    void compareWith(synth::ui::EqCompareSource& source, const juce::String& eqUuid,
                     std::shared_ptr<std::vector<juce::String>> ticks = nullptr) {
        compare = std::make_unique<synth::ui::EQCompare>(*this, *curve, *hint, source, eqUuid);
        if (ticks != nullptr)
            compare->getModel().shareTicks(std::move(ticks));
        compareSource = &source;
        compareEq = eqUuid;
        resized();
    }

    /** Works the window's toolbar controls for this EQ until unbindControls() or the end of this, which must come
     * first: `spectrum` shows and hides the curve's spectrum (the curve follows its state now), and `suggest` runs
     * Suggest when compareWith() gave the body a project. */
    void bindControls(synth::ui::CardIconToggle& spectrum, synth::ui::EQSuggestControls& suggestControls) {
        unbindControls();
        boundSpectrum = &spectrum;
        curve->setShowSpectrum(spectrum.getToggleState());
        spectrum.onClick = [this] { curve->setShowSpectrum(boundSpectrum->getToggleState()); };
        if (compare == nullptr || compareSource == nullptr)
            return;
        suggest =
            std::make_unique<synth::ui::EQSuggest>(suggestControls, *curve, *hint, *compareSource, compareEq, *compare);
        suggest->setUndoManager(undoManager);
    }

    void unbindControls() {
        suggest.reset();
        if (boundSpectrum != nullptr)
            boundSpectrum->onClick = nullptr;
        boundSpectrum = nullptr;
    }

    /** While the whole song is scanned nothing here listens: it plays silently and far too fast. */
    void setScanning(bool scanning) {
        curve->setSpectrumPaused(scanning);
        if (compare != nullptr)
            compare->getLayer().setPaused(scanning);
        if (suggest != nullptr)
            suggest->setScanning(scanning);
    }

    /** Fires when Escape is pressed. Left unset, Escape closes the dialog window hosting this
     *  content. */
    std::function<void()> onRequestClose;

    /** Hands a key this window does not use (undo, redo, play/stop) to the app; see makeAppShortcutRelay. */
    std::function<bool(const juce::KeyPress&)> onAppShortcut;

    bool keyPressed(const juce::KeyPress& key) override {
        if (key != juce::KeyPress::escapeKey)
            return curve->zoomKeyPressed(key) || (onAppShortcut && onAppShortcut(key));
        if (suggest != nullptr && suggest->escape())
            return true;
        if (onRequestClose)
            onRequestClose();
        else
            synth::ui::closeHostingWindow(*this);
        return true;
    }

    /** Lets an undo or redo glide the window's curve (EQCurveComponent::setUndoManager). */
    void setUndoManager(AppUndoManager* manager) {
        undoManager = manager;
        curve->setUndoManager(manager);
        if (suggest != nullptr)
            suggest->setUndoManager(manager);
    }

    /** Resolves the curve's keys, and every tooltip that names one, through `manager`. Must outlive this window. */
    void setShortcutManager(const ShortcutManager* manager) {
        curve->setShortcutManager(manager);
        zoomBar->refreshTooltip(manager);
        hint->followShortcuts();
    }

    /** Forwards the undo bracketing hooks to the hosted curve. */
    void setGestureCallbacks(std::function<void()> onStart, std::function<void()> onEnd) {
        curve->onGestureStart = std::move(onStart);
        curve->onGestureEnd = std::move(onEnd);
    }

    static constexpr int kDefaultWidth = 820;
    static constexpr int kDefaultHeight = 464;
    static constexpr int kMinWidth = 480;
    static constexpr int kMinHeight = 290; // the smallest window keeps a 212 px curve with a suggestion's row above
    static constexpr int kPad = 10;
    static constexpr int kTopPad = 8;
    static constexpr int kHintGap = 4;
    static constexpr int kZoomBarRoom = synth::ui::PointZoomBar::kHeight + 2;

    /** How much a body of `bounds` magnifies the hint line and the band chips: 1 up to the opening size, then in step
     *  with the curve's dots and grid labels. */
    static float textScaleFor(juce::Rectangle<int> bounds) noexcept {
        // The curve's size under a one-row strip at scale 1: the real one shrinks as the strip grows, which would feed
        // the scale back into itself.
        constexpr int kOneChipRow = 22;
        constexpr int kBelowCurve = kOneChipRow + kHintGap + synth::ui::EQHintLine::kHeight + kZoomBarRoom;
        const auto dots = [](int width, int height) {
            return synth::ui::eqWindowDotScale({width - 2 * kPad, height - kTopPad - kPad - kBelowCurve}, 1.0f);
        };
        return std::max(1.0f, dots(bounds.getWidth(), bounds.getHeight()) / dots(kDefaultWidth, kDefaultHeight));
    }

    // Testing hooks
    EQCurveComponent& getCurve() { return *curve; }
    synth::ui::EQBandStrip& getStrip() { return *strip; }
    synth::ui::EQHintLine& getHintForTest() { return *hint; }
    synth::ui::PointZoomBar& getZoomBar() { return *zoomBar; }
    synth::ui::EQCompare* getCompare() { return compare.get(); }
    synth::ui::EQSuggest* getSuggest() { return suggest.get(); }

private:
    std::unique_ptr<EQCurveComponent> curve;
    std::unique_ptr<synth::ui::PointZoomBar> zoomBar; // after curve, whose view it follows
    std::unique_ptr<synth::ui::EQBandStrip> strip;
    std::unique_ptr<synth::ui::EQHintLine> hint; // after curve, which it listens to
    synth::ui::CardIconToggle* boundSpectrum = nullptr;
    juce::WeakReference<synth::ui::EqCompareSource> compareSource;
    juce::String compareEq;
    AppUndoManager* undoManager = nullptr;
    std::unique_ptr<synth::ui::EQCompare> compare; // after the curve and the hint line, which it holds on to
    std::unique_ptr<synth::ui::EQSuggest> suggest; // last: it holds on to the three above

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQWindow)
};
