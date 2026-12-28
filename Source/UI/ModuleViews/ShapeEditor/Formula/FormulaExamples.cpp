// FormulaExamples.cpp -- the ready-made formulas of the box's Examples menu.
#include "FormulaPanel.h"

namespace synth::ui {

const std::vector<FormulaExample>& formulaExamples(FormulaTarget target) {
    static const std::vector<FormulaExample> shapes{
        {"Sine", "sin(pi*x)"},
        {"Wobble that grows from the middle", "sin(3*pi*x)*x"},
        {"Ramp up", "x"},
        {"Slow start, fast end", "2*((x+1)/2)^3-1"},
        {"Dip", "2*abs(x)-1"},
        {"Four steps", "floor(2*x+2)/1.5-1"},
        {"Ringing out", "cos(6*pi*x)*exp(-2*(x+1))"},
        {"Two pulses", "sign(sin(2*pi*x))"},
    };
    static const std::vector<FormulaExample> tables{
        {"Sine that speeds up", "sin(pi*x*(1+4*w))"},
        {"Sine to square", "sin(pi*x)*(1+12*w)"},
        {"Saw to triangle", "x*(1-w)+(2*abs(x)-1)*w"},
        {"Bell harmonics", "sin(pi*x)*(1-w)+sin(7*pi*x)*w"},
        {"Narrowing pulse", "sign(x+0.9*w)"},
        {"Folded sine", "sin(pi*sin(pi*x)*(0.5+3*w))"},
        {"Sine", "sin(pi*x)"},
    };
    return target == FormulaTarget::Wavetable ? tables : shapes;
}

} // namespace synth::ui
