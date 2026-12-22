// When the pictures for a headset are due (dreamcomp, PCVR at the headset's own rate).
//
// The game makes a frame every 16.68 ms; a headset shows one every 13.9 (72 Hz), 11.1 (90 Hz) or
// 8.3 ms (120 Hz). Each game frame N gets a moment S(N) on the headset's clock, evenly spaced however
// unevenly the frames are made. A headset picture due between S(N-1) and S(N) shows the game that
// far between the two frames, so motion is even at any rate. It costs one game frame of delay: both
// ends must exist when the first picture between them is drawn.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace dream::render {

// The headset's side, in nanoseconds. `display` is the moment on its clock the latest picture asked
// for will be seen, `offset` what turns this machine's steady clock into that moment for a picture
// being asked for now.
struct HeadsetBeat {
    std::int64_t display = 0, period = 0, offset = 0;
};

class HeadsetClock {
public:
    struct Picture {
        std::int64_t display = 0;  // when it will be seen
        float t = 1.0f;            // 0: the older game frame, 1: the newer
    };
    static constexpr std::int64_t kGameFrame = 16'683'333;  // 59.94 Hz
    static constexpr std::int64_t kMinMargin = 3'000'000, kMaxMargin = 12'000'000;

    void reset() { started_ = false; }

    // A game frame was finished at `now` (steady clock). Fills `out` with the pictures to draw from
    // it and the one before; `whole` says there is nothing to blend with.
    void frame(const HeadsetBeat& b, std::int64_t now, std::vector<Picture>& out, bool& whole) {
        out.clear();
        whole = false;
        const std::int64_t gap = started_ ? now - last_ : 0;
        const auto n = static_cast<std::int64_t>(
            std::llround(static_cast<double>(gap) / static_cast<double>(kGameFrame)));
        last_ = now;
        const std::int64_t span = std::clamp<std::int64_t>(n, 1, 3) * kGameFrame;
        // The first picture after the older frame must still be drawn in time: that one is asked for
        // `offset` after it is needed.
        const std::int64_t aim = now + b.offset + margin_ + span;
        std::int64_t from = shown_;
        shown_ += span;
        const std::int64_t error = aim - shown_;
        if (!started_ || n > 3 || std::abs(error) > 2 * kGameFrame) {
            started_ = whole = true;
            shown_ = aim;
            from = aim - span;
            // After a pause the pictures run on from the last one the headset asked for.
            next_ = std::max(next_, b.display + b.period / 2);
            if (next_ > shown_ + 4 * b.period)
                next_ = b.display + b.period / 2;
        } else {
            shown_ += error / 16;
        }
        if (b.period <= 0)
            return;
        // The headset's own grid; nothing for a moment already being shown.
        const std::int64_t first = std::max(next_, b.display + b.period / 2);
        std::int64_t k = (first - b.display + b.period - 1) / b.period;
        for (; out.size() < 6; ++k) {
            const std::int64_t d = b.display + k * b.period;
            if (d > shown_)
                break;
            const double t = static_cast<double>(d - from) / static_cast<double>(shown_ - from);
            out.push_back({d, static_cast<float>(std::clamp(t, 0.0, 1.0))});
            next_ = d + b.period / 2;
        }
    }
    // The headset wanted a picture that was not there yet: allow more time. It comes back slowly.
    void late() { margin_ = std::min(margin_ + 1'000'000, kMaxMargin); }
    void on_time() { margin_ = std::max(margin_ - 2'000, kMinMargin); }
    std::int64_t margin() const { return margin_; }

private:
    bool started_ = false;
    std::int64_t last_ = 0;    // steady clock, the previous frame
    std::int64_t shown_ = 0;   // S(N), headset clock
    std::int64_t next_ = 0;    // pictures before this moment have been handed out
    std::int64_t margin_ = 5'000'000;
};

}  // namespace dream::render
