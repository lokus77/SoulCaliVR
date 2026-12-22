// Vibration mixing (dreamcomp). The game's vibration pack commands and the port's own hit pulses
// become one level per player, sent to whatever vibrates (a gamepad, VR controllers).
//
// The pack's motor takes a while to spin down, so games end pulses, or drop from full to low, after
// a frame or a few. Modern motors stop at once and such a pulse is hardly felt: every level the
// game asks for is therefore held for at least kHold (longer when strong). Times are in seconds.
#pragma once

#include <algorithm>

namespace dream::render {

class RumbleMix {
public:
    static constexpr double kHold = 0.12, kHoldStrong = 0.25;

    // A command from the game: strength 0..1 for `seconds`; 0 stops it.
    void game(double now, float strength, double seconds) {
        if (strength <= 0.0f) {
            game_until_ = now;
            return;
        }
        last_game_ = now;
        level_ = strength;
        game_until_ = now + seconds;
        if (strength >= peak_ || now >= peak_until_) {
            peak_ = strength;
            peak_until_ = now + (strength >= 0.8f ? kHoldStrong : kHold);
        }
    }
    // A pulse of the port's own (a hit it saw land). Only while the game vibrates at all: with
    // the game's vibration option off it sends no commands, and this stays silent too.
    void hit(double now, float strength, double seconds) {
        if (now - last_game_ > kGameActive)
            return;
        if (strength >= hit_ || now >= hit_until_) {
            hit_ = strength;
            hit_until_ = now + seconds;
        }
    }
    // Ends whatever is running (the game is held still, so it cannot stop its own pulse).
    void silence(double now) { game_until_ = peak_until_ = hit_until_ = now; }
    float level(double now) const {
        float v = now < game_until_ ? level_ : 0.0f;
        if (now < peak_until_)
            v = std::max(v, peak_);
        if (now < hit_until_)
            v = std::max(v, hit_);
        return v;
    }
    // True when the device must be told: the level changed, or it is time to renew a pulse
    // (sent as kPulse seconds, so nothing keeps vibrating if the game stops calling).
    static constexpr double kPulse = 0.3;
    bool update(double now, float& out) {
        out = level(now);
        if (out == sent_ && (out == 0.0f || now - sent_at_ < kPulse * 0.6))
            return false;
        sent_ = out;
        sent_at_ = now;
        return true;
    }

private:
    static constexpr double kGameActive = 30.0;
    float level_ = 0, peak_ = 0, hit_ = 0, sent_ = 0;
    double game_until_ = 0, peak_until_ = 0, hit_until_ = 0, sent_at_ = 0, last_game_ = -1e9;
};

}  // namespace dream::render
