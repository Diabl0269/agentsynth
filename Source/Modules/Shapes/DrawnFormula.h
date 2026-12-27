#pragma once

// DrawnFormula.h -- one shape that can be drawn or typed. The side that was edited last leads: a typed formula is
// played as typed, a drawing is played as drawn and its formula follows it. No UI: the "Draw or type" box, its big
// editor and the LFO's shape window all keep their picture and their field in step through this.
#include "Modules/Lfo/LfoCustomWave.h"
#include "ShapeFormula.h"
#include <optional>

namespace synth::shapes {

class DrawnFormula {
public:
    DrawnFormula(ShapeFormula::Variables variables = ShapeFormula::Variables::x, double pictureW = 0.0);

    /** Types `text`. A formula that reads leads from now on; one with a mistake keeps the last good picture. */
    void type(const juce::String& text);
    /** Draws `wave` (sanitised here); the text becomes its formula. */
    void draw(LfoCustomWave wave);

    /** The place in a table a formula with w is pictured at. */
    void setPictureW(double w);

    const juce::String& getText() const noexcept { return text_; }
    /** What to show and to put points on: the drawing, or the typed formula as the few points one would draw it with.
     */
    const LfoCustomWave& getPicture() const noexcept { return picture_; }
    /** The shape that plays, for a place that keeps curves: the drawing itself, or the whole typed formula. */
    LfoCustomWave getWave() const;

    /** The typed formula while it leads; none for a drawing, an empty field or a mistake. */
    const std::optional<ShapeFormula>& getFormula() const noexcept { return formula_; }
    bool isDrawn() const noexcept { return drawn_; }
    /** False for an empty field and for a mistake. */
    bool isUsable() const noexcept { return drawn_ || formula_.has_value(); }
    const juce::String& getProblem() const noexcept { return problem_; } ///< empty unless the text has a mistake
    /** How near a drawing's formula is, in words; empty while a typed formula leads. */
    juce::String getMatchText() const;

    bool operator==(const DrawnFormula& other) const {
        return text_ == other.text_ && drawn_ == other.drawn_ && picture_ == other.picture_;
    }

private:
    ShapeFormula::Variables variables_;
    double pictureW_;
    juce::String text_, problem_;
    LfoCustomWave picture_;
    std::optional<ShapeFormula> formula_;
    bool drawn_ = false;
    float miss_ = 0.0f;
};

/** The points a person would draw `wave` with: at most `maxPoints`, or `wave` itself when it needs more. */
LfoCustomWave withFewPoints(const LfoCustomWave& wave, int maxPoints = 64);

} // namespace synth::shapes
