// Vibration mixing (rumble.h).
#include "dream/render/rumble.h"

#include "doctest.h"

using dream::render::RumbleMix;

TEST_CASE("rumble: a one-frame full pulse is held, then falls to the level that followed") {
    RumbleMix m;
    float v = 0;
    m.game(1.0, 1.0f, 5.0);
    CHECK(m.update(1.0, v));
    CHECK(v == 1.0f);
    m.game(1.017, 0.28f, 5.0);
    CHECK_FALSE(m.update(1.017, v));
    CHECK(m.level(1.24) == 1.0f);
    CHECK(m.level(1.26) == 0.28f);
    m.game(1.3, 0.0f, 0.0);
    CHECK(m.level(1.31) == 0.0f);
}

TEST_CASE("rumble: a stop right after a weak pulse does not cancel it") {
    RumbleMix m;
    m.game(1.0, 0.1f, 5.0);
    m.game(1.02, 0.0f, 0.0);
    CHECK(m.level(1.1) == 0.1f);
    CHECK(m.level(1.13) == 0.0f);
}

TEST_CASE("rumble: hits need the game's own vibration to be on") {
    RumbleMix m;
    m.hit(1.0, 0.7f, 0.2);
    CHECK(m.level(1.1) == 0.0f);
    m.game(2.0, 0.1f, 5.0);
    m.hit(2.05, 0.7f, 0.2);
    CHECK(m.level(2.1) == 0.7f);
    m.game(2.15, 0.0f, 0.0);
    CHECK(m.level(2.2) == 0.7f);
    CHECK(m.level(2.26) == 0.0f);
}

TEST_CASE("rumble: silence ends every pulse") {
    RumbleMix m;
    m.game(1.0, 1.0f, 5.0);
    m.hit(1.0, 0.7f, 0.4);
    m.silence(1.05);
    CHECK(m.level(1.06) == 0.0f);
}

TEST_CASE("rumble: a long pulse is renewed and its end is sent once") {
    RumbleMix m;
    float v = 0;
    m.game(1.0, 0.5f, 1.0);
    CHECK(m.update(1.0, v));
    CHECK_FALSE(m.update(1.1, v));
    CHECK(m.update(1.2, v));
    CHECK(m.update(2.01, v));
    CHECK(v == 0.0f);
    CHECK_FALSE(m.update(2.1, v));
}
