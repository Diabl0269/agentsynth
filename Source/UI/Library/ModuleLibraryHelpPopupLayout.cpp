// ModuleLibraryHelpPopupLayout.cpp -- the help column's layout: every section and row at the viewport's visible width.
#include "UI/Library/ModuleLibraryHelpPopup.h"

#include "UI/Layout/ViewportWidth.h"

namespace synth::ui {

void ModuleLibraryHelpPopup::layoutColumn() {
    synth::ui::layoutAtVisibleWidth(viewport_, [this](int visibleWidth) {
        const int width = visibleWidth > 0 ? visibleWidth : kContentWidth;
        int y = 0;
        for (auto& section : sections_) {
            section.header->setBounds(0, y, width, kHeaderHeight);
            y += kHeaderHeight;
            int rowY = 0;
            for (auto& row : section.body) {
                row->layoutForWidth(width);
                row->setBounds(0, rowY, width, row->getPreferredHeight());
                rowY += row->getPreferredHeight();
            }
            const int height = bodyHeight(section);
            section.holder->setBounds(0, y, width, height);
            y += height + kSectionGap;
        }
        column_.setSize(width, juce::jmax(y, 1));
    });
}

} // namespace synth::ui
