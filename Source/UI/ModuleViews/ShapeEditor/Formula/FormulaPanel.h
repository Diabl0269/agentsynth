#pragma once

// FormulaPanel.h -- the formula box: a live picture, the line of maths, a line that says what x is or what is wrong,
// and Examples, Save and Use. One box for the automation lanes, the LFO and the Wavetable; what differs is
// FormulaSetup. It changes nothing until Use, and closes itself afterwards. Open it through FormulaPopover.
#include "FormulaField.h"
#include "FormulaPicture.h"
#include "Modules/Shapes/ShapeFormula.h"
#include <functional>

namespace synth::ui {

enum class FormulaTarget { Lane, Lfo, Wavetable };

struct FormulaSetup {
    FormulaTarget target = FormulaTarget::Lane;
    juce::String text; ///< what the field starts with
    /** Wavetable: the table position the picture (and a saved shape) is taken at. */
    double pictureW = 0.0;
    /** Use was pressed, or Return, on a formula that reads. */
    std::function<void(const synth::shapes::ShapeFormula&)> onUse;
};

/** A ready-made formula of the Examples menu. */
struct FormulaExample {
    const char* name;
    const char* text;
};
const std::vector<FormulaExample>& formulaExamples(FormulaTarget target);

class FormulaPanel : public juce::Component {
public:
    static constexpr int kWidth = 290;
    static constexpr int kHeight = 203; ///< with a formula of one line; the field and the box grow with it
    static constexpr double kGrowMs = 160.0;

    explicit FormulaPanel(FormulaSetup setup);
    ~FormulaPanel() override;

    /** Types `text` into the field, as the Examples menu does. */
    void setText(const juce::String& text);
    /** Return, or the Use button: hands the formula over and closes. Does nothing but say why on a mistake. */
    void use();

    FormulaField& getField() noexcept { return field_; }
    juce::TextButton& getExamplesButton() noexcept { return examples_; }
    juce::TextButton& getSaveButton() noexcept { return save_; }
    juce::TextButton& getUseButton() noexcept { return use_; }
    FormulaPicture& getPicture() noexcept { return picture_; }
    juce::String getHint() const { return hint_.getText(); }
    bool showsMistake() const noexcept { return mistake_; }
    juce::PopupMenu makeExamplesMenu();
    /** Moves a running growth to `ms` after its start. */
    void stepGrowthForTest(double ms) { growth_.stepForTest(ms); }

    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void lookAndFeelChanged() override;

private:
    void read();
    void save();
    void openExamples();
    void applyColours();
    void applyFonts();
    void fitField();
    void setFieldHeight(int height);
    juce::String restingHint() const;

    FormulaSetup setup_;
    std::optional<synth::shapes::ShapeFormula> formula_; ///< none while the field is empty or has a mistake
    bool mistake_ = false;

    juce::Label title_{"title", "Formula"};
    FormulaPicture picture_;
    FormulaField field_;
    juce::Label hint_;
    juce::TextButton examples_, save_{"Save..."}, use_;

    int fieldHeight_ = FormulaField::kOneLineHeight, fieldHeightWanted_ = FormulaField::kOneLineHeight;
    std::optional<juce::VBlankAnimatorUpdater> vblank_;
    AnimationDriver growth_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FormulaPanel)
};

} // namespace synth::ui
