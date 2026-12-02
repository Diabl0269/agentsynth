#pragma once

// One gesture's hold on AppTooltipWindow::blockHoverTips, in its own header so a component can own one without
// pulling the tooltip window in.

namespace synth::ui {

/** set(true) blocks at most once, and going away unblocks, so an owner deleted mid-drag cannot leave every tooltip
 *  blocked. */
class HoverTipBlock {
public:
    HoverTipBlock() = default;
    ~HoverTipBlock() { set(false); }
    HoverTipBlock(const HoverTipBlock&) = delete;
    HoverTipBlock& operator=(const HoverTipBlock&) = delete;
    void set(bool block) noexcept;

private:
    bool held_ = false;
};

} // namespace synth::ui
