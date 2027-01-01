// ColourPick.cpp -- see ColourPick.h. The serial counts scopes of both kinds and the last kind decides, so a drag that
// starts before a slow surface has looked cancels the pick it had not seen yet.
#include "UI/Layout/KeyGlide/ColourPick.h"

namespace synth::ui {

namespace {
struct State {
    ColourPick::Kind current = ColourPick::Kind::None;
    ColourPick::Kind last = ColourPick::Kind::None;
    int serial = 0;
};
State& state() noexcept {
    static State s;
    return s;
}
} // namespace

ColourPick::ColourPick(Kind kind) noexcept
    : outer_(state().current) {
    auto& s = state();
    s.current = kind;
    s.last = kind;
    ++s.serial;
}

ColourPick::~ColourPick() { state().current = outer_; }

bool ColourPick::isPicking() noexcept { return state().current == Kind::Pick; }

bool ColourPick::takeSince(int& seen) noexcept {
    const auto& s = state();
    const bool unseen = seen != kNeverLooked && s.serial != seen;
    seen = s.serial;
    return isPicking() || (unseen && s.last == Kind::Pick);
}

bool ColourPick::draggedSince(int& seen) noexcept {
    const auto& s = state();
    const bool unseen = seen != kNeverLooked && s.serial != seen;
    seen = s.serial;
    return s.current == Kind::Drag || (unseen && s.last == Kind::Drag);
}

} // namespace synth::ui
