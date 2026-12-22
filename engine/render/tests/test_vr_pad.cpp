#include "doctest.h"

#include "dream/render/vr_pad.h"

using namespace dream::render;

namespace {
float at(const VrPadMix& m, PadControl c) { return m.value[static_cast<unsigned>(c)]; }
}  // namespace

TEST_CASE("vr pad: a grip standing for a button has a threshold and slack") {
    bool held = false;
    const std::pair<float, float> steps[] = {
        {0.2f, 0.0f}, {0.45f, 0.0f}, {0.6f, 1.0f}, {0.4f, 1.0f}, {0.2f, 0.0f}, {0.4f, 0.0f}};
    for (const auto& [in, out] : steps) {
        VrPadMix m;
        m.add(PadControl::A, in, held);
        CHECK(at(m, PadControl::A) == out);
    }
}

TEST_CASE("vr pad: triggers keep their travel, buttons give all of it") {
    VrPadMix m;
    bool l = false, x = false;
    m.add(PadControl::LeftTrigger, 0.25f, l);
    m.add(PadControl::RightTrigger, 1.0f, x);
    CHECK(at(m, PadControl::LeftTrigger) == 0.25f);
    CHECK(at(m, PadControl::RightTrigger) == 1.0f);
}

TEST_CASE("vr pad: two buttons for one control, and one for none") {
    VrPadMix m;
    bool p = false, q = false, r = false;
    m.add(PadControl::A, 1.0f, p);
    m.add(PadControl::A, 0.0f, q);
    m.add(PadControl::Count, 1.0f, r);
    CHECK(at(m, PadControl::A) == 1.0f);
    float sum = 0.0f;
    for (float v : m.value) sum += v;
    CHECK(sum == 1.0f);
}

TEST_CASE("vr pad: assigning moves a button, and replaces the one that was there") {
    VrPadLayout l;
    l.assign(PadControl::A, 0, VrButton::GripRight);
    CHECK(l[VrButton::GripRight] == PadControl::A);
    CHECK(l[VrButton::A] == PadControl::Count);
    l.assign(PadControl::A, 1, VrButton::X);  // a second one; X leaves the control it had
    CHECK(l.button_for(PadControl::A, 0) == VrButton::X);
    CHECK(l.button_for(PadControl::A, 1) == VrButton::GripRight);
    CHECK(l.button_for(PadControl::X, 0) == VrButton::Count);
    l.assign(PadControl::A, 0, VrButton::X);  // the same again changes nothing
    CHECK(l[VrButton::X] == PadControl::A);
    l.clear(PadControl::A);
    CHECK(l.button_for(PadControl::A, 0) == VrButton::Count);
}

TEST_CASE("vr pad: text and back, and bad text") {
    VrPadLayout l;
    l.assign(PadControl::A, 0, VrButton::GripRight);
    l.assign(PadControl::RightTrigger, 0, VrButton::X);
    VrPadLayout m;
    m.read(l.text());
    CHECK(m == l);
    VrPadLayout n;
    n.read("");
    n.read("a b: :x zz:a grip_l:nonsense grip_r:start");
    CHECK(n == VrPadLayout{});
}
