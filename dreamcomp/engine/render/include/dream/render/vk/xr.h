// PCVR through OpenXR (dreamcomp): the game on a large virtual screen in a headset, played with
// the headset's controllers.
//
// The frame the window shows is copied into an OpenXR swapchain and
// submitted as a quad layer, so the runtime's compositor places it in the world and re-projects it
// at the headset's own refresh rate; the game keeps its own 60 Hz. With beat(), eyes_at() and
// `when`, the caller can draw a picture of its own for each refresh (headset_clock.h). A thread of its own runs the
// OpenXR frame loop, so the headset's pacing (72-120 Hz) never throttles the guest, and submits on
// a second Vulkan queue where the GPU offers one (ContextHooks::second_queue).
//
// The controllers become pad input for player 0 (ExternalPad, merged by Window::poll()):
//
//   left stick         analogue stick, and the d-pad past half travel
//   A B X Y, triggers,
//   grips              what set_layout() says (vr_pad.h); by default A B X Y and the triggers
//   left menu button   Start (also: a short left stick click)
//   left stick click   held: the menu (take_menu_press())
//   right stick        up/down: screen size, left/right: screen distance
//   right stick click  recentre the screen in front of you
//
// Order: init() before the window is created (it fills ContextHooks with the extensions and the
// GPU the runtime wants), start() once the context exists, then publish_*() from the game thread
// after every presented frame. Built without OpenXR, init() just fails.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "dream/render/headset_clock.h"
#include "dream/render/immersive.h"
#include "dream/render/stereo.h"
#include "dream/render/vr_pad.h"

#include <vulkan/vulkan.h>

namespace dream::render::vk {

class Context;

class XrScreen {
public:
    XrScreen();
    ~XrScreen();
    XrScreen(const XrScreen&) = delete;
    XrScreen& operator=(const XrScreen&) = delete;

    // Whether this build has OpenXR at all.
    static bool compiled() noexcept;

    // Creates the OpenXR instance and finds a headset. Call before Window::create(). False with
    // `error` set when there is no runtime or no headset; the game then runs on the monitor only.
    bool init(std::string& error);
    // Session, swapchain (`width` x `height`, the resolution of the picture in the headset),
    // controllers and the frame thread. `ctx` must have been created after init().
    bool start(Context& ctx, std::uint32_t width, std::uint32_t height, std::string& error);
    void stop();

    // Hands the latest frame to the headset. Game thread only. `image` is a colour image the
    // renderer has finished with, in `layout` (SHADER_READ_ONLY_OPTIMAL or
    // TRANSFER_SRC_OPTIMAL), and is left in that same layout.
    void publish_image(VkImage image, VkImageLayout layout, std::uint32_t width,
                       std::uint32_t height, std::int64_t when = 0);
    // Pictures at the headset's own rate: beat() says when it wants them (false: not now, publish
    // as they come), eyes_at() where the eyes will be then, and `when` in the publish calls which
    // moment a picture is for (0: as soon as possible). picture_count(): moments that had theirs in
    // time, and that had not.
    bool beat(HeadsetBeat& out) const;
    void picture_count(std::uint64_t& in_time, std::uint64_t& late) const;
    // Stereo (stereo.h): the screen becomes a window on the scene. eye_views() says where the
    // player's eyes are relative to it, left then right; the caller draws the frame for each and
    // hands both over with publish_stereo() (images in SHADER_READ_ONLY_OPTIMAL). eye_views() is
    // false until the headset has been located.
    bool eye_views(StereoEye out[2]) const;
    void publish_stereo(VkImage left, VkImage right, std::uint32_t w, std::uint32_t h,
                        std::int64_t when = 0);
    // Immersive (immersive.h): the eyes themselves, and pictures that fill the view. The caller
    // draws eye_width() x eye_height() for each of `eyes.view` and hands both over with the same
    // `eyes`, from which the headset corrects for the head having moved since. Set `allow_world`
    // before start() or eye_width() is 0.
    struct Eyes {
        EyeView view[2];     // relative to where the player was centred
        float raw[2][11];    // the runtime's own pose and angles
    };
    bool allow_world = false;
    // What the buttons stand for in the game. Any time, any thread.
    void set_layout(const VrPadLayout& layout);
    // The buttons held now, whatever they stand for: bit n is VrButton n. For a menu of our own.
    // Any thread.
    unsigned buttons() const;
    std::uint32_t eye_width() const noexcept;
    std::uint32_t eye_height() const noexcept;
    bool world_eyes(Eyes& out) const;
    void publish_world(VkImage left, VkImage right, std::uint32_t w, std::uint32_t h,
                       const Eyes& eyes, std::int64_t when = 0);
    bool eyes_at(std::int64_t display, StereoEye out[2], Eyes& world) const;
    // publish_image() for a frame that only exists on the host: RGBA8888, row 0 on top.
    void publish_pixels(const std::uint32_t* rgba, std::uint32_t width, std::uint32_t height);
    // A menu over the game: premultiplied RGBA8888, on a layer of its own nearer than the screen,
    // the same apparent size whatever the screen's. Stays until hide_menu(). Any thread.
    void publish_menu(const std::uint32_t* rgba, std::uint32_t width, std::uint32_t height);
    void hide_menu();
    // True once after the player asked for the menu (left stick held down).
    bool take_menu_press();
    // The screen straight ahead of the player again, at the next headset frame.
    void recentre();

    // "VirtualDesktopXR 1.0.x", once init() succeeded.
    std::string runtime_name() const;
    // Vibrates both controllers: strength 0..1 for `ms` milliseconds, 0 stops. Any thread; the
    // frame thread sends it, and a newer call replaces one not sent yet (rumble.h keeps pulses
    // long enough).
    void rumble(float strength, unsigned ms);
    // The headset asked the application to quit (the user closed it from the headset's menu).
    bool exit_requested() const noexcept;

    // The screen: metres from the head when recentred, and width (height follows the picture).
    // The right stick changes them too. Any thread.
    static constexpr float kMinDistance = 0.6f, kMaxDistance = 10.0f;
    static constexpr float kMinWidth = 0.5f, kMaxWidth = 12.0f;
    std::atomic<float> distance{2.5f};
    std::atomic<float> screen_width{3.2f};
    // Strength of the depth effect and of head movement: 1 is true to life, 0 flat.
    std::atomic<float> depth{1.0f};
    // Immersive: how far the player has moved back from where the game's camera stands, and up.
    // The right stick changes them while a world is shown; recentring clears them.
    static constexpr float kMaxBack = 2.5f, kMaxUp = 1.5f;
    std::atomic<float> back{0.0f}, up{0.0f};

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

}  // namespace dream::render::vk
