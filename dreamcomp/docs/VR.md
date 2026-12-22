# PCVR (OpenXR)

Setting `vr` (menu: VR, VR mode): `false`, `true` (3D, default when on), `flat` or
`immersive` (titles that support it: Soulcalibur EU); `vr_camera` `follow` (default) or `steps`; `vr_rate` `headset` (default) or
`game`; `vr_depth` in percent; `vr_size` and `vr_distance` in metres (menu: VR tab). Flags: `--vr`, `--vr-flat`, `--vr-immersive`, `--vr-follow`, `--vr-game-rate`, `--vr-depth N`, `--vr-distance M`,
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

## The headset's own rate (72, 80, 90, 120 Hz)

`vr_rate = headset` (menu: VR, Smoothness; at once): one picture per refresh of the headset, whatever its
rate, in every VR mode. The game stays at 60 Hz. The rate itself is set in the headset's software (Virtual
Desktop); the log says `xr: headset at N Hz`. Before, at 90 Hz one picture in three was shown twice.

| Step | Where |
|---|---|
| Which moments need a picture, and how far between the last two game frames each lies | `HeadsetClock`, `headset_clock.h` |
| The game in between: fighters blended in space, in metres, seen from the newer camera, so what stands still does not move | `WorldBlender`, `interpolate.h`; screen modes use `blend_frames()` |
| The eyes where they will be at that moment | `XrScreen::beat()`, `eyes_at()` |
| Drawn by the game thread, right after the game's frame, for a given moment | `Live::draw_paced()`, `when` in `publish_*()` |

Cost: one game frame of delay (16.7 ms) plus a margin of 3 to 12 ms that grows when pictures come late.
`vr_rate = game` is the old path. Movies and other frames read from video memory go out as they come.
Tests: `test_headset_rate.cpp`.

Measured 2026-12-22 with the pretend runtime (RTX 4070 Ti, scripted fight, real speed):

| | Pictures on time | Repeated in 23 steps of a camera move | Game thread per game frame |
|---|---|---|---|
| Immersive, 72 Hz | 3700 of 3716 | 0 | 1.1 ms |
| Immersive, 90 Hz | 4627 of 4647 | 0 | 1.3 ms |
| 3D screen, 90 Hz | 4533 of 4550 | 0 | 1.1 ms |
| Flat, 120 Hz (menus) | 3392 of 3408 | 0 | 1.8 ms (with validation) |
| `game`, 90 Hz | - | 7 | - |

The late ones fall in loading screens and the first fight's texture uploads. Same validation messages as before.

## Immersive mode

The player stands in the stage, at life size (the game's unit is the metre), instead of looking at a
screen. Menus, character select, the VS screen and movies stay on the screen.

| Step | Where |
|---|---|
| The port says when it knows the game's camera, and opens the view | `PortInfo::camera`, `open_view`; `Extension::world_camera`, `open_view` |
| Strips sorted (scene, HUD panel, fades, background), the scaling undone | `open_out()`, `engine/render/src/immersive.cpp`, tests `test_immersive.cpp` |
| Where the player stands | `follow()` |
| Vertices to an eye: one 3x4 matrix on (x, y, 1, 1/w) | `eye_matrices()`; `place()` in the shaders, mode bits 10 and 11 |
| The monitor's usual picture from the same list | `picture_matrices()` |
| Eyes at the headset's own size, field of view and pose | `Live::render_world`, `XrScreen::publish_world()`: a projection layer |

**Opening the view.** The game sends only what its narrow picture needs, and drops whole floor tiles
that reach behind the point it draws from. While a scene shows, the EU port scales the projection to
0.1 and draws from 10 m behind the game's camera (hook `set_view`, `0x8C03F3A0`, called once a frame
with the camera). Everything within 79 degrees of the view's axis then arrives. Found with hardware
breakpoints in a fight: only drawing code reads those matrices. Same number of renders and the same time per frame as
without it (2446 renders in 2850 frames).

| Fact (EU, measured 2026-12-22) | Value |
|---|---|
| Screen structure `0x8C2D6120` | centre +8/+12, focal length +16 (614.71 px), scale x/y +24/+28 |
| `set_view(r4)` | camera to world, 4x4 row vectors: x right, y down, z forward, position in the fourth row |
| View matrix, `0x8C2D6274` | world to camera, with the scale in its x and y columns; read when the render starts. The structure's scale is already the next frame's then |
| Columns of fire | their width is in unscaled pixels, their height is not (`open_sprite()`) |

**The player's place.** The world must not drift past someone standing still. The player keeps a level spot
until the game's camera has turned 30 degrees or gone 1.6 m, then changes place at once, no more than
every 45 frames; a cut in the picture acts immediately. `follow` glides with the camera
and is the default: on the headset the user found it looks better than the steps (2026-12-22). Eye height 1.3
to 1.8 m. Right stick: up and down for height, sideways for nearer or farther; its click puts it back.

**Menus over the scene.** The game stacks menu layers by 1/w (2000 to 2210 in the pause menu) and
hides a lower menu behind the box of the one above. HUD and menus therefore keep their own order in
the top 36 % of the depth range, and the scene stays below it. Lists are cut with user tile clips: the shader
cuts them in the game's pixels (`v_screen`). In 0.3.0 both were wrong: pause > Options showed the
pause menu's text through it, and the command list showed a fifth row over its footer.

**Faces torn apart (fixed 2026-12-22).** Vertices that hang from several bones are summed with weights whose
low 16 bits hold the vertex's number, so they add up to 1 +- 0.004. The vertex slides along the line of sight by that
share of its distance: 8 mm from the game's camera, up to 43 mm from 10 m behind it. Teeth and the far side of the head
came through the face. The EU port keeps the real sum of each vertex's weights (hook `skin`, `0x8C03D300`) and
divides by it before projection (`project_skin`, `0x8C03D378`), only while the view is open. Same frame
against the ordinary view: the fighters' vertices went from up to 35 mm off to mostly under 10 mm (the ordinary view's own error).
Looked at before and after: Kilik, Sophitia, Taki, both men in the Takamatsu and Money Pit intros.
The ordinary view's list and picture are byte-identical.

**Negative result.** With the view open, the scripted fight does not play out as without it (same clock
and frame count, other moves). Read as the effects drawing more random numbers when more of them are visible; not proven.

## The controllers' buttons

`XrScreen::set_layout()` (`engine/render/include/dream/render/vr_pad.h`, tests `test_vr_pad.cpp`) says which pad
control each button stands for; a port sets it with `PortInfo::vr_pad`. Default: A B X Y and the
triggers as printed, grips unused. A trigger or grip standing for a button is pressed from half its
travel and let go below 30 %.

The player changes it in the Controls tab, from the headset: a profile next to the controller's and
the keyboard's, and the one Edit Profile opens when the port sets a layout. Its picture is our own
(`tools/make_vr_icon.py`). A box waits until every button is let go, then takes the first one pressed
(`MenuUi::vr_capture_tick()`, `XrScreen::buttons()`); the menu button cancels. A button stands for one
control, so it leaves the box it had. Saved at once as `vr_pad`
(`a:x b:y x:rtrigger y:ltrigger trigger_l:none ...`), empty while it is the port's own; read by
`Core::vr_pad`. In the other two profiles any button of the headset cancels a waiting box. In the
launcher the profile can be seen, cleared and reset, not captured: OpenXR starts with the game.

Soulcalibur EU's default, chosen by the user, for the game's own TYPE A setup:

| Headset | Dreamcast | In a fight |
|---|---|---|
| Right A, right B | X, Y | horizontal and vertical attack (A, B) |
| Right trigger | B | kick (K); back in menus |
| Right grip | A | guard (G); confirms in menus |
| Left X | R | A+B+K |
| Left Y | L | guard |
| Left trigger, left grip | - | - |

The game's X also confirms in its main and options menus and character select, so right A still does.

## The menu in the headset

Left stick held for 0.4 s opens the in-game menu (`XrScreen::take_menu_press()`); a shorter click is
Start, as before. A selects, B, Start or another hold closes, triggers change tab.

| Piece | Where |
|---|---|
| Picture | `XrScreen::publish_menu()`: a quad layer and swapchain of its own, at 0.7 of the screen's distance (1.6 m at most), about 48 degrees high whatever the screen's size |
| Input | `Live::vr_menu_input()` turns the controllers into SDL pad events, the path a pad takes; A, B and the triggers as printed (`XrScreen::buttons()`), whatever they are in the game |
| Pause | `Core::guest_paused()`: the game waits while the menu is open in a headset; vibration stops |
| After closing | The game sees no buttons until all are let go (closing with B is not a kick) |
| VR tab | Depth, size, distance and recentre act at once; VR mode with Apply, 3D/flat without a restart |
| Remembering | `Core::keep_vr_view()`: writes the view, from the menu or the right stick, once still for a second |

The launcher, before the game starts, is on the monitor only.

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
every level sent. The user confirmed it on the headset.

## Testing without a headset

`--vr-preview M` draws both eyes with the head M metres to the right; screenshots also write
`-L`/`-R` files. Checked 2026-12-22: fight at 0, +0.4 and -0.4 m, character select, VS, menus and
part of the attract mode at +0.3 m, no gaps; the window's picture is byte-identical to before.

The headset menu was checked with a pretend OpenXR runtime (`XR_RUNTIME_JSON`; not in the repository)
that plays scripted controllers and dumps the layers, with Vulkan validation, in RGBA and BGRA: open,
tabs, depth, size, recentre, 3D to flat, close with B held, short click as Start.

With the mode off, 15 of 15 pictures (monitor and both eyes) are byte-identical to 0.2.0.

Immersive mode, same day, with the pretend runtime (projection layer, uneven fields of view, head
turned and moved) and `--vr-preview` with `--vr-preview-yaw D`: two stages, HUD, shadows, swing trails,
height and distance, recentre, the menu over the scene, 3D to immersive and back while playing.
Sizes of the translucent strips compared texture by texture with the ordinary view. No new
validation messages.

## Not verified / limits

- Immersive mode works on a headset (user report, 2026-12-22). Not measured: scale, frame time and long-session
  comfort there. Only two stages were looked at. Turned far to the side, what lies more than 79 degrees
  from the game's view is missing (black); so is what is behind the player beyond 10 m.
- The virtual screen, the 3D mode, vibration and the menu work on a headset (user report, 2026-12-22). Not measured:
  latency, long-session comfort, each controller binding, runtimes other than the user's.
- The headset's own rate has not been tried on a real headset: smoothness, delay and the load there are
  not known. With `vr_rate = game` the eyes are drawn at 60 Hz, and the compositor re-projects the screen,
  not the parallax.
- The game's culling limits how far to the side one can look. Frames read from video memory
  (movies) are flat.
