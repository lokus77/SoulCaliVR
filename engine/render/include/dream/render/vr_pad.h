// Which pad control each button of a headset's controllers stands for (dreamcomp). A title sets its
// own (host_ext.h, Extension::vr_pad); the defaults are the letters printed on the controllers.
#pragma once

#include <algorithm>
#include <array>

#include "dream/render/input.h"

namespace dream::render {

// PadControl::Count: the button does nothing.
struct VrPadLayout {
    PadControl a = PadControl::A, b = PadControl::B;  // right hand
    PadControl x = PadControl::X, y = PadControl::Y;  // left hand
    PadControl trigger_left = PadControl::LeftTrigger, trigger_right = PadControl::RightTrigger;
    PadControl grip_left = PadControl::Count, grip_right = PadControl::Count;
};

// Adds the buttons up. Several may stand for one control: the one pressed furthest counts.
class VrPadMix {
public:
    void clear() { value.fill(0.0f); }
    // `held`: this button's state from the last frame. A trigger or grip standing for a button is
    // pressed from half its travel until it is nearly let go, so a finger resting on it is not.
    void add(PadControl to, float v, bool& held) {
        held = v > (held ? 0.3f : 0.5f);
        if (to == PadControl::Count)
            return;
        const bool analogue = to == PadControl::LeftTrigger || to == PadControl::RightTrigger;
        float& out = value[static_cast<unsigned>(to)];
        out = std::max(out, analogue ? std::clamp(v, 0.0f, 1.0f) : held ? 1.0f : 0.0f);
    }
    std::array<float, kPadControlCount> value{};
};

}  // namespace dream::render
