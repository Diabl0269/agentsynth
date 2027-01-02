#pragma once

// ShapeNameLine.h -- the line above a card's curve that says which shape it shows (its dot's colour and name) or that
// it is the blend (the ring's mark). A press opens a list of both, so a shape can be chosen while the map is hidden.
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class AppUndoManager;

namespace synth::ui {

class RestoredColourGlide; // UI/Layout/KeyGlide/RestoredColourGlide.h

class ShapeNameLine : public juce::Button {
public:
    static constexpr int kHeight = 20;

    struct Shown {
        juce::String name;                    ///< the shape's name; "Blend" for the blend
        std::function<juce::Colour()> colour; ///< the dot's colour, read at each paint; unset draws the ring's mark
    };

    ShapeNameLine();
    ~ShapeNameLine() override;

    /** An undo or redo of the shown shape's colour eases too. */
    void setUndoManager(AppUndoManager* undo);

    /** The old name fades into the new one; a colour picked for the shown shape eases, a dragged one lands. */
    void setShown(Shown shown);
    const juce::String& getShownName() const noexcept { return shown_.name; }
    /** The note at the right end naming the dashed line, while that is drawn. */
    void setNoteShown(bool shown) { note_.setShown(shown); }
    bool isNoteShown() const noexcept { return note_.isShown(); }

    /** The dot's colour as painted now, and a step of its ease (tests). */
    juce::Colour getDrawnColourForTest() const { return drawnColour(); }
    void stepColourGlideForTest(double ms);

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    void paintName(juce::Graphics& g, const Shown& shown, juce::Colour dot, float alpha, bool highlighted) const;
    juce::Colour drawnColour() const;

    Shown shown_;
    Shown before_;
    ShownFade fade_{*this}; ///< 1 once `shown_` has replaced `before_`
    FadeAmount note_{*this};
    std::unique_ptr<RestoredColourGlide> colourGlide_; ///< key 0: the shown dot's colour after a pick
};

} // namespace synth::ui
