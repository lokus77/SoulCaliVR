// Which pad control each button of a headset's controllers stands for (dreamcomp). A title sets its
// own (host_ext.h, Extension::vr_pad); the defaults are the letters printed on the controllers.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include "dream/render/input.h"

namespace dream::render {

enum class VrButton : unsigned { A, B, X, Y, TriggerLeft, TriggerRight, GripLeft, GripRight, Count };
constexpr unsigned kVrButtonCount = static_cast<unsigned>(VrButton::Count);

// What a button may stand for; the sticks, the d-pad and Start are fixed.
constexpr bool vr_pad_control(PadControl c) {
    return c == PadControl::A || c == PadControl::B || c == PadControl::X || c == PadControl::Y ||
           c == PadControl::LeftTrigger || c == PadControl::RightTrigger;
}

struct VrPadLayout {
    // PadControl::Count: the button does nothing.
    std::array<PadControl, kVrButtonCount> to{
        PadControl::A,           PadControl::B,            PadControl::X,     PadControl::Y,
        PadControl::LeftTrigger, PadControl::RightTrigger, PadControl::Count, PadControl::Count};
    PadControl& operator[](VrButton b) { return to[static_cast<unsigned>(b)]; }
    PadControl operator[](VrButton b) const { return to[static_cast<unsigned>(b)]; }
    bool operator==(const VrPadLayout& o) const { return to == o.to; }

    // The nth button standing for `c`, or Count.
    VrButton button_for(PadControl c, unsigned nth) const {
        for (unsigned i = 0; i < kVrButtonCount; ++i)
            if (to[i] == c && nth-- == 0)
                return static_cast<VrButton>(i);
        return VrButton::Count;
    }
    // `b` stands for `c` from now on, in place of the nth button that did, if there was one. A
    // button stands for one control, so it leaves the one it had.
    void assign(PadControl c, unsigned nth, VrButton b) {
        const VrButton old = button_for(c, nth);
        if (old != VrButton::Count)
            (*this)[old] = PadControl::Count;
        (*this)[b] = c;
    }
    void clear(PadControl c) { std::replace(to.begin(), to.end(), c, PadControl::Count); }

    // For a settings file: "a:x b:y ... grip_l:none".
    static constexpr const char* kKeys[kVrButtonCount] = {
        "a", "b", "x", "y", "trigger_l", "trigger_r", "grip_l", "grip_r"};
    std::string text() const {
        std::string s;
        for (unsigned i = 0; i < kVrButtonCount; ++i)
            s += std::string(i ? " " : "") + kKeys[i] + ":" +
                 (to[i] == PadControl::Count ? "none" : pad_control_key(to[i]));
        return s;
    }
    // Buttons the text does not name, or names wrongly, stay as they are.
    void read(std::string_view s) {
        while (!s.empty()) {
            const std::string_view word = s.substr(0, s.find(' '));
            s.remove_prefix(std::min(s.size(), word.size() + 1));
            const auto colon = word.find(':');
            if (colon == std::string_view::npos)
                continue;
            const std::string_view value = word.substr(colon + 1);
            PadControl c = PadControl::Count;
            if (value != "none" && !(pad_control_from_key(value, c) && vr_pad_control(c)))
                continue;
            for (unsigned i = 0; i < kVrButtonCount; ++i)
                if (word.substr(0, colon) == kKeys[i])
                    to[i] = c;
        }
    }
};

// Adds the buttons up. Several may stand for one control: the one pressed furthest counts.
class VrPadMix {
public:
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
