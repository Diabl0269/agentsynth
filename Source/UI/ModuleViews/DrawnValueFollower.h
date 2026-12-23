#pragma once

// DrawnValueFollower.h -- one plotted value of a module view, travelling with the control that drives it: while a
// restore glides the control, the value goes from what was plotted to the live one by the same share of the way, so
// picture and control move and land together. docs/layout/undo-glide.md.

#include <cmath>
#include <optional>

namespace synth::ui {

/** How a control is drawn while a restore glides it (nothing while it rests). */
struct DrawnControl {
    double proportion = 0.0; // along its travel, now
    double resting = 0.0;    // where it lands
    float value = 0.0f;      // the value at `proportion`
    float alpha = 1.0f;      // below 1 only during the Reduce Motion fade
};

class DrawnValueFollower {
public:
    /** `logarithmic`: a frequency, eased by ratio. */
    explicit DrawnValueFollower(bool logarithmic = false)
        : logarithmic_(logarithmic) {}

    /** What to plot now. `plotted` is what the view shows (nothing yet: none). The processor may still report the old
     *  `live` value for a block after the restore, so the travelled share decides, not the difference between them. */
    float follow(float live, std::optional<float> plotted, const std::optional<DrawnControl>& control) {
        if (!control.has_value()) {
            travelling_ = false;
            return live;
        }
        if (!travelling_ || control->resting != resting_) {
            travelling_ = true;
            resting_ = control->resting;
            start_ = control->proportion;
            from_ = plotted.value_or(control->value);
        }
        const double span = resting_ - start_;
        const float share = std::abs(span) < 1.0e-6 ? 1.0f : (float)((control->proportion - start_) / span);
        if (logarithmic_ && from_ > 0.0f && live > 0.0f)
            return from_ * std::pow(live / from_, share);
        return from_ + (live - from_) * share;
    }

private:
    bool logarithmic_;
    bool travelling_ = false;
    double start_ = 0.0, resting_ = 0.0;
    float from_ = 0.0f;
};

} // namespace synth::ui
