// MidiDestinationPickerLayout.cpp -- the destination rows, stacked at the viewport's visible width.
#include "UI/Timeline/MidiDestinationPicker.h"

#include "UI/Layout/ViewportWidth.h"

namespace synth::ui {

void MidiDestinationPicker::layoutRowColumn() {
    // The visible width is 0 until the viewport has a size (the constructor's first refreshRows()); resized() runs
    // this again once real bounds exist.
    synth::ui::layoutAtVisibleWidth(viewport_, [this](int width) {
        // A row the search takes out keeps a slot squeezed to its fade's progress(), so the rows below slide up
        // while it goes; one that comes back opens its slot the same way.
        int y = 0;
        for (size_t i = 0; i < rows_.size(); ++i) {
            if (!fades_.occupies(i))
                continue;
            const int h = fades_.slot(i, rows_[i]->getPreferredHeight());
            rows_[i]->setBounds(0, y, width, h);
            y += h;
        }
        rowColumn_.setSize(width, juce::jmax(y, 1));
    });
}

} // namespace synth::ui
