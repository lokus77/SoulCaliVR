// Soulcalibur (Europe, T1401D V1.001): what this port tells dreamcomp. The USA port's
// enhancements (widescreen, idle-loop skip) use USA addresses and are not carried over until their
// PAL counterparts are measured.
#include "dreamcomp/port.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "dream/runtime/host_ext.h"
#include "dream/runtime/system.h"

namespace {

// The fighters' life: floats, 240 full, in two structures 0x86E0 apart (measured 2026-12-22: RAM
// dumps against the life bars of an Arcade fight). Life falls in one step, on the frame of the hit.
constexpr std::uint32_t kLife[2] = {0x2C1B9C, 0x2CA27C};  // offsets from 0x8C000000
constexpr float kFullLife = 240.0f;

// Vibration for blows that connect. The game's own pulse is the same whether the player's blow
// lands or only cuts the air, and the lowest there is; a hit adds one that grows with the damage,
// stronger for the player who takes it. Silent while the game's vibration option is off.
void hit_vibration(dream::System& sys, dreamcomp::Settings&) {
    static float last[2] = {};
    const auto& vibrate = dream::host::host_controls().vibrate;
    for (unsigned i = 0; i < 2; ++i) {
        float life = 0.0f;
        std::memcpy(&life, sys.memory.ram() + kLife[i], sizeof life);
        const float damage = last[i] - life;
        const bool valid = life >= 0.0f && life <= kFullLife && last[i] <= kFullLife;
        last[i] = life;
        // A whole bar at once is a round being set up, not a blow.
        if (!vibrate || !valid || !(damage >= 2.0f) || damage >= 200.0f)
            continue;
        const float d = std::min(damage / 60.0f, 1.0f);
        vibrate(i, 0.6f + 0.4f * d, 200u + static_cast<unsigned>(200.0f * d));
        vibrate(1u - i, 0.35f + 0.45f * d, 130u + static_cast<unsigned>(120.0f * d));
    }
}

const dreamcomp::PortInfo kInfo = [] {
    dreamcomp::PortInfo p;
    p.id = "soulcalibur_eu";
    p.title = "Soulcalibur (Europe)";
    p.players = 2;
    p.on_vblank = &hit_vibration;
    return p;
}();
dreamcomp::RegisterPort g_register(kInfo);

}  // namespace
