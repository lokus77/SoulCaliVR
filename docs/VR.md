# PCVR (OpenXR)

Setting `vr` (menu: Graphics, VR mode): `false`, `true` (3D, default when on) or `flat`; `vr_depth`
in percent (menu: VR depth). Flags: `--vr`, `--vr-flat`, `--vr-depth N`, `--vr-distance M`,
`--vr-size M`. The monitor window stays as it is. Controls: `vk/xr.h`.

## How the 3D works

A display list has no camera, but every vertex carries 1/w. The virtual screen is treated as a
window: each eye is drawn from its real position relative to the glass, by a projective transform
of (x, y, 1/w) in the vertex shader (`engine/render/include/dream/render/stereo.h` has the
derivation). It gives stereo and head parallax without knowing the game's focal length; depth is
stretched if the window's angle differs from the game's field of view.

| Piece | Where |
|---|---|
| Convergence, 2D/3D classification | `plan_stereo()`, `engine/render/src/stereo.cpp`, tests `test_stereo.cpp` |
| Vertex transform | `place()` in `geometry.vert` and `modvol.vert`; off (`eye.z = 0`) for the window |
| Eye targets | `Live::render_eyes` in `boot_main.cpp`: two more `Offscreen`s per game render |
| Eye positions, swapchain | `locate_eyes()`, `publish_stereo()` in `xr.cpp`; one quad layer per eye |

Rules measured on Soulcalibur (EU, fight frame 3000): characters at 1/w 0.24-0.36, stage below
0.05, HUD at shared depths 0.184-0.205, hit sparks alone at theirs.

- The glass sits at the 60th percentile of on-screen 3D depths (never so far that the nearest 5 %
  comes out beyond 1.67x), follows at 10 % per render, jumps on a cut (ratio 1.6).
- Flat strips sharing a depth are HUD: all drawn at one depth, the HUD's own, so occlusion by
  characters agrees with the stereo. Fades, backdrops and overlay layers stay on the glass.
- Under 200 3D vertices, or a mesh over 20x farther than the 2D layers (character select): the
  whole frame is 2D, on the glass.

## Vibration

The game drives the emulated Puru Puru Pack (`maple.cpp`). `RumbleMix` (`engine/render/include/dream/
render/rumble.h`) holds each level at least 120 ms (250 ms when strong) and mixes in the port's own hit
pulses (`HostControls::vibrate`); the result goes to player 1's pad and to both VR controllers, scaled
by the `rumble` setting. The controllers' amplitude starts at 0.35, as they barely answer below that.

Soulcalibur ships with vibration **off**: Options, Controller Setup, Vibration. What it sends:

| Condition word | When | Read as |
|---|---|---|
| `0x003B7011` | heavy blow taken, one frame | 1.0 |
| `0x0028..2A2011` | blow or fall, held | 0.28 |
| `0x00270011`, `0x00280011` | the player's attack, landing or not; some blows taken | 0.07 (was wrongly read as off) |
| `0x00000010` | stop | 0 |

A landed blow is told from a miss by the opponent's life (`hit_vibration` in the EU port; floats at
`0x8C2C1B9C` and `0x8C2CA27C`, 240 full). Checked on a scripted fight (2026-12-22): every loss of life on
either side gives a pulse of 0.45 or more; with the game's option off, none. `DREAM_RUMBLE_LOG=1` prints
every level sent. The strength has not been judged on a headset since this change.

## Testing without a headset

`--vr-preview M` draws both eyes with the head M metres to the right; screenshots also write
`-L`/`-R` files. Checked 2026-12-22: fight at 0, +0.4 and -0.4 m, character select, VS, menus and
part of the attract mode at +0.3 m, no gaps; the window's picture is byte-identical to before.

## Not verified / limits

- The virtual screen and the 3D mode work on a headset (user report, 2026-12-22). Not measured:
  latency, long-session comfort, each controller binding, runtimes other than the user's.
- The eyes are drawn at the game's 60 Hz; the compositor re-projects the screen, not the parallax.
- The game's culling limits how far to the side one can look. Frames read from video memory
  (movies) are flat. No dreamcomp menus in the headset.
