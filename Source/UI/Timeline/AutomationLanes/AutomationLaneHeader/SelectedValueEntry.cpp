#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/SelectedValueEntry.h"

namespace synth::ui {

SelectedValueEntry::SelectedValueEntry(juce::Component& row, LaneValueReadout& readout)
    : readout_(readout)
    , field_(row) {
    readout.onPress = [this] { open(); };
}

void SelectedValueEntry::open() {
    auto edit = begin ? begin() : std::nullopt;
    if (!edit.has_value())
        return;
    field_.parse = edit->parse;
    field_.onCommit = [this, commit = edit->commit](double) { commit(field_.getText()); };
    field_.setReturnFocus(&readout_);
    field_.openCentred(readout_.getBounds().getCentre(), edit->text, edit->name);
}

} // namespace synth::ui
