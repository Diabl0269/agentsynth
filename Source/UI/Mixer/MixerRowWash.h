#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <utility>
#include <vector>

// MixerRowWash.h (docs/mixer/row-selection.md): the rows of an insert or send list that are selected
// together, and the accent wash each of them fades in with. The panel owns the selection and hands every list its
// range.
namespace synth::ui {

class FadeAmount;

class MixerRowWash {
public:
    explicit MixerRowWash(juce::Component& list);
    ~MixerRowWash();

    /** Selects rows `first..last`; fewer than two rows selects none. */
    void setRange(int first, int last);
    /** The list's rows are new: drops the selection, and the next setRange() lands without a fade. */
    void reset();
    /** The rows an edit of `row` acts on, first..last: the whole selection when it holds `row`, else `row` alone. */
    std::pair<int, int> rowsActedOn(int row) const noexcept;
    bool contains(int row) const noexcept { return first_ >= 0 && row >= first_ && row <= last_; }

    /** Paints row `row`'s wash over `area`. */
    void paint(juce::Graphics& g, int row, juce::Rectangle<int> area) const;
    /** `text`, readable on the strip and on row `row`'s wash over it. */
    juce::Colour readable(juce::Colour text, int row) const;

private:
    float amount(int row) const;

    juce::Component& list_;
    std::vector<std::unique_ptr<FadeAmount>> rows_; // by row index, made as a row is first selected
    int first_ = -1;
    int last_ = -1;
    bool landNext_ = true;
};

} // namespace synth::ui
