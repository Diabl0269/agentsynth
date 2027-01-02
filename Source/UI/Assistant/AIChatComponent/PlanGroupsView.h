#pragma once

#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "PlanRowView.h"
#include "StepIcons.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Theme/Theme.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth {

// The changes of an edit plan as one block per kind (Added, Removed, Updated; an empty one is left out), each with its
// count in a mark, then the "Not done" line. More than kFoldOver rows fold to the first kShownPerGroup of each block
// (removals always show) behind one button, "Show all N changes" / "Show less", the only Tab stop here. To a screen
// reader each block is a group named "Added, 3" that holds its rows.
class PlanGroupsView : public juce::Component {
public:
    static constexpr int kFoldOver = 6;
    static constexpr int kShownPerGroup = 2;

    PlanGroupsView();
    ~PlanGroupsView() override;

    /** `notDone` is the whole line ("Not done: ..."), empty for none; `applied` starts the icons as checks. */
    void setRows(const std::vector<PlanChangeRow>& rows, const juce::String& notDone, bool applied);
    int rowCount() const { return (int)entries_.size(); }
    /** The icon of row `i`, in the order the rows were given; null out of range. */
    synth::ui::StepIconView* icon(int i) const {
        return i >= 0 && i < rowCount() ? entries_[(size_t)i].icon.get() : nullptr;
    }
    /** Every block's name and rows, as one sentence. */
    juce::String spoken() const;
    int heightFor(int width) const;
    void setColours(const synth::theme::Colors& colours);
    bool isOpen() const { return open_; }

    /** The fold moved: the owner lays out again. */
    std::function<void()> onHeightChanged;

    void resized() override;

private:
    class Block;
    class NotDoneLine;
    struct Entry {
        std::unique_ptr<PlanRowView> row;
        std::unique_ptr<synth::ui::StepIconView> icon;
        bool folded = false; // hidden until Show all
    };

    void setOpen(bool open);
    void nameFoldButton();
    float foldShown() const { return fade_ != nullptr ? fade_->progress() : 1.0f; }

    bool open_ = false;
    synth::theme::Colors colours_;
    std::vector<std::unique_ptr<Block>> blocks_;
    std::vector<Entry> entries_; // after blocks_: a row leaves its block before the block goes
    juce::TextButton foldButton_;
    std::unique_ptr<NotDoneLine> notDone_;
    std::unique_ptr<synth::ui::FadeVisibility> fade_; // last: it holds the folded rows and icons
};

} // namespace synth
