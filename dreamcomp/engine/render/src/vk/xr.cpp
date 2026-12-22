// See xr.h.
#include "dream/render/vk/xr.h"

#ifndef DREAM_HAVE_OPENXR

namespace dream::render::vk {

struct XrScreen::Impl {};
XrScreen::XrScreen() = default;
XrScreen::~XrScreen() = default;
bool XrScreen::compiled() noexcept { return false; }
bool XrScreen::init(std::string& error) {
    error = "this build has no OpenXR";
    return false;
}
bool XrScreen::start(Context&, std::uint32_t, std::uint32_t, std::string& error) {
    error = "this build has no OpenXR";
    return false;
}
void XrScreen::stop() {}
void XrScreen::publish_image(VkImage, VkImageLayout, std::uint32_t, std::uint32_t, std::int64_t) {}
bool XrScreen::beat(HeadsetBeat&) const { return false; }
bool XrScreen::eyes_at(std::int64_t, StereoEye*, Eyes&) const { return false; }
void XrScreen::picture_count(std::uint64_t& a, std::uint64_t& b) const { a = b = 0; }
void XrScreen::publish_pixels(const std::uint32_t*, std::uint32_t, std::uint32_t) {}
bool XrScreen::eye_views(StereoEye*) const { return false; }
void XrScreen::publish_stereo(VkImage, VkImage, std::uint32_t, std::uint32_t, std::int64_t) {}
std::uint32_t XrScreen::eye_width() const noexcept { return 0; }
std::uint32_t XrScreen::eye_height() const noexcept { return 0; }
bool XrScreen::world_eyes(Eyes&) const { return false; }
void XrScreen::publish_world(VkImage, VkImage, std::uint32_t, std::uint32_t, const Eyes&, std::int64_t) {}
void XrScreen::rumble(float, unsigned) {}
void XrScreen::publish_menu(const std::uint32_t*, std::uint32_t, std::uint32_t) {}
void XrScreen::hide_menu() {}
bool XrScreen::take_menu_press() { return false; }
void XrScreen::set_layout(const VrPadLayout&) {}
unsigned XrScreen::buttons() const { return 0; }
void XrScreen::recentre() {}
std::string XrScreen::runtime_name() const { return {}; }
bool XrScreen::exit_requested() const noexcept { return false; }

}  // namespace dream::render::vk

#else

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#include "dream/render/input.h"
#include "dream/render/vk/context.h"
#include "dream/render/vk/present.h"
#include "dream/render/vk/resources.h"
#include "dream/render/vk/window.h"

#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

namespace dream::render::vk {

namespace {

// Pictures by the headset's clock wait their turn: up to four at 120 Hz. Those past the third are
// made when first needed.
constexpr int kSlots = 8, kFirstSlots = 3;
// Only copied from and to; sampled because AttachmentImage makes a view, which needs some use.
constexpr VkImageUsageFlags kMailUsage =
    VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

std::vector<std::string> split_spaces(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}

VkFormat unorm_twin(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R8G8B8A8_SRGB: return VK_FORMAT_R8G8B8A8_UNORM;
    case VK_FORMAT_B8G8R8A8_SRGB: return VK_FORMAT_B8G8R8A8_UNORM;
    default: return f;
    }
}

void image_barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                   VkAccessFlags src_access, VkAccessFlags dst_access,
                   VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage) {
    VkImageMemoryBarrier b{};
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.srcAccessMask = src_access;
    b.dstAccessMask = dst_access;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, nullptr, 0, nullptr, 1, &b);
}

// Rotates (0, 0, -1) by `q`: where a pose is looking.
XrVector3f forward_of(const XrQuaternionf& q) {
    // v' = v + 2w(q x v) + 2 q x (q x v), with v = (0, 0, -1).
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    return {-2.0f * (x * z + w * y), -2.0f * (y * z - w * x), -(1.0f - 2.0f * (x * x + y * y))};
}

}  // namespace

struct XrScreen::Impl {
    XrInstance instance = XR_NULL_HANDLE;
    XrSystemId system = XR_NULL_SYSTEM_ID;
    XrSession session = XR_NULL_HANDLE;
    XrSpace local = XR_NULL_HANDLE, view = XR_NULL_HANDLE;
    XrSwapchain swapchain = XR_NULL_HANDLE;
    std::vector<XrSwapchainImageVulkanKHR> sc_images;
    XrEnvironmentBlendMode blend = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    std::string runtime;
    bool has_pico_profile = false;

    PFN_xrGetVulkanInstanceExtensionsKHR get_instance_exts = nullptr;
    PFN_xrGetVulkanDeviceExtensionsKHR get_device_exts = nullptr;
    PFN_xrGetVulkanGraphicsDeviceKHR get_device = nullptr;
    PFN_xrGetVulkanGraphicsRequirementsKHR get_requirements = nullptr;

    // Controllers.
    XrActionSet set = XR_NULL_HANDLE;
    XrAction stick_l = XR_NULL_HANDLE, stick_r = XR_NULL_HANDLE;
    XrAction trig_l = XR_NULL_HANDLE, trig_r = XR_NULL_HANDLE;
    XrAction grip_l = XR_NULL_HANDLE, grip_r = XR_NULL_HANDLE;
    std::mutex layout_mutex;
    VrPadLayout layout;
    bool pressed[kVrButtonCount]{};     // VrPadMix::add()
    std::atomic<unsigned> buttons{0};  // XrScreen::buttons()
    XrAction btn_a = XR_NULL_HANDLE, btn_b = XR_NULL_HANDLE, btn_x = XR_NULL_HANDLE,
             btn_y = XR_NULL_HANDLE, menu = XR_NULL_HANDLE, click_l = XR_NULL_HANDLE,
             click_r = XR_NULL_HANDLE;
    XrAction haptic = XR_NULL_HANDLE;  // both hands
    std::mutex rumble_mutex;
    bool rumble_new = false;
    float rumble_strength = 0.0f;
    unsigned rumble_ms = 0;

    Context* ctx = nullptr;
    std::uint32_t width = 0, height = 0;  // the screen's picture
    std::uint32_t eye_w = 0, eye_h = 0;   // immersive: an eye's view; 0: not offered
    // The images hold two pictures side by side, each at the corner of a cell that fits either kind.
    std::uint32_t cell_w = 0, cell_h = 0;
    VkFormat sc_format = VK_FORMAT_UNDEFINED;  // the swapchains'
    VkFormat mail_format = VK_FORMAT_R8G8B8A8_UNORM;

    // The mailbox: the game thread writes a slot that is neither waiting nor being read, then queues
    // it; the frame thread copies the newest one due into the swapchain. One without a moment of its
    // own replaces all that wait.
    struct Slot {
        AttachmentImage image;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        HostBuffer staging;       // publish_pixels
        AttachmentImage upload;   // publish_pixels: the host frame at its own size
        std::uint32_t up_w = 0, up_h = 0;
        bool queued = false;      // published, not taken yet
        std::uint64_t seq = 0;
        XrTime when = 0;          // the moment it is for; 0: as soon as possible
        bool stereo = false;      // left and right halves hold an eye each; else only the left
        bool world = false;       // they are views of the world, drawn for `eyes`
        Eyes eyes;
    } slots[kSlots];
    std::mutex mail_mutex;
    int reading = -1;
    std::uint64_t seq = 0;
    std::int64_t timed_at = 0;             // steady clock: the last picture with a moment
    std::uint64_t hits = 0, misses = 0;    // moments of that kind that had theirs, or not
    float aspect = 4.0f / 3.0f;
    VkCommandPool game_pool = VK_NULL_HANDLE;

    // The frame thread's own.
    VkCommandPool xr_pool = VK_NULL_HANDLE;
    VkCommandBuffer xr_cmd = VK_NULL_HANDLE;
    VkFence xr_fence = VK_NULL_HANDLE;
    std::thread thread;
    std::atomic<bool> quit{false};
    std::atomic<bool> exit_requested{false};
    bool running = false;   // session begun
    bool released_once = false;
    bool centred = false;
    XrPosef screen_pose{{0, 0, 0, 1}, {0, 0, -2.5f}};
    bool recentre_was = false;

    std::atomic<float>* distance = nullptr;
    std::atomic<float>* screen_width = nullptr;
    std::atomic<float>* depth = nullptr;
    std::atomic<bool> recentre_asked{false};
    std::atomic<bool> menu_press{false};
    bool click_was = false, click_used = false;  // left stick click
    float click_held = 0.0f, start_pulse = 0.0f;

    // Where the eyes are, for the game thread to draw from (eye_views()).
    mutable std::mutex eye_mutex;
    StereoEye eyes[2];
    bool eyes_valid = false;
    Eyes world_eyes;
    std::atomic<float>*back = nullptr, *up = nullptr;
    // Frame thread: what the released swapchain image holds.
    bool shown_stereo = false, shown_world = false;
    Eyes shown_eyes;

    bool check(XrResult r, const char* what, std::string& error) {
        if (XR_SUCCEEDED(r))
            return true;
        char buf[XR_MAX_RESULT_STRING_SIZE] = "?";
        if (instance)
            xrResultToString(instance, r, buf);
        error = std::string(what) + " failed: " + buf;
        return false;
    }

    XrAction make_action(const char* name, const char* label, XrActionType type) {
        XrActionCreateInfo ai{XR_TYPE_ACTION_CREATE_INFO};
        ai.actionType = type;
        std::snprintf(ai.actionName, sizeof ai.actionName, "%s", name);
        std::snprintf(ai.localizedActionName, sizeof ai.localizedActionName, "%s", label);
        XrAction a = XR_NULL_HANDLE;
        xrCreateAction(set, &ai, &a);
        return a;
    }

    XrPath path(const char* s) {
        XrPath p = XR_NULL_PATH;
        xrStringToPath(instance, s, &p);
        return p;
    }

    bool make_swapchain(std::uint32_t w, std::uint32_t h, XrSwapchain& chain,
                        std::vector<XrSwapchainImageVulkanKHR>& images, std::string& error) {
        XrSwapchainCreateInfo sw{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sw.usageFlags =
            XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
        sw.format = sc_format;
        sw.sampleCount = 1;
        sw.width = w;
        sw.height = h;
        sw.faceCount = 1;
        sw.arraySize = 1;
        sw.mipCount = 1;
        if (!check(xrCreateSwapchain(session, &sw, &chain), "xrCreateSwapchain", error))
            return false;
        std::uint32_t n = 0;
        xrEnumerateSwapchainImages(chain, 0, &n, nullptr);
        images.assign(n, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
        return check(xrEnumerateSwapchainImages(
                         chain, n, &n, reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data())),
                     "xrEnumerateSwapchainImages", error);
    }

    void suggest(const char* profile,
                 const std::vector<std::pair<XrAction, const char*>>& bindings) {
        std::vector<XrActionSuggestedBinding> b;
        for (const auto& [a, p] : bindings) b.push_back({a, path(p)});
        XrInteractionProfileSuggestedBinding sb{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        sb.interactionProfile = path(profile);
        sb.countSuggestedBindings = static_cast<std::uint32_t>(b.size());
        sb.suggestedBindings = b.data();
        const XrResult r = xrSuggestInteractionProfileBindings(instance, &sb);
        if (XR_FAILED(r))
            std::printf("xr: bindings for %s refused (%d)\n", profile, static_cast<int>(r));
    }

    bool make_actions(std::string& error) {
        XrActionSetCreateInfo si{XR_TYPE_ACTION_SET_CREATE_INFO};
        std::snprintf(si.actionSetName, sizeof si.actionSetName, "gameplay");
        std::snprintf(si.localizedActionSetName, sizeof si.localizedActionSetName, "Gameplay");
        if (!check(xrCreateActionSet(instance, &si, &set), "xrCreateActionSet", error))
            return false;
        stick_l = make_action("stick_left", "Stick", XR_ACTION_TYPE_VECTOR2F_INPUT);
        stick_r = make_action("stick_right", "Screen size and distance", XR_ACTION_TYPE_VECTOR2F_INPUT);
        trig_l = make_action("trigger_left", "L trigger", XR_ACTION_TYPE_FLOAT_INPUT);
        trig_r = make_action("trigger_right", "R trigger", XR_ACTION_TYPE_FLOAT_INPUT);
        grip_l = make_action("grip_left", "L grip", XR_ACTION_TYPE_FLOAT_INPUT);
        grip_r = make_action("grip_right", "R grip", XR_ACTION_TYPE_FLOAT_INPUT);
        btn_a = make_action("button_a", "A", XR_ACTION_TYPE_BOOLEAN_INPUT);
        btn_b = make_action("button_b", "B", XR_ACTION_TYPE_BOOLEAN_INPUT);
        btn_x = make_action("button_x", "X", XR_ACTION_TYPE_BOOLEAN_INPUT);
        btn_y = make_action("button_y", "Y", XR_ACTION_TYPE_BOOLEAN_INPUT);
        menu = make_action("start", "Start", XR_ACTION_TYPE_BOOLEAN_INPUT);
        click_l = make_action("start_alt", "Menu (hold), Start (click)", XR_ACTION_TYPE_BOOLEAN_INPUT);
        click_r = make_action("recentre", "Recentre screen", XR_ACTION_TYPE_BOOLEAN_INPUT);

        haptic = make_action("rumble", "Vibration", XR_ACTION_TYPE_VIBRATION_OUTPUT);

        const std::vector<std::pair<XrAction, const char*>> touch = {
            {haptic, "/user/hand/left/output/haptic"},
            {haptic, "/user/hand/right/output/haptic"},
            {stick_l, "/user/hand/left/input/thumbstick"},
            {stick_r, "/user/hand/right/input/thumbstick"},
            {trig_l, "/user/hand/left/input/trigger/value"},
            {trig_r, "/user/hand/right/input/trigger/value"},
            {grip_l, "/user/hand/left/input/squeeze/value"},
            {grip_r, "/user/hand/right/input/squeeze/value"},
            {btn_a, "/user/hand/right/input/a/click"},
            {btn_b, "/user/hand/right/input/b/click"},
            {btn_x, "/user/hand/left/input/x/click"},
            {btn_y, "/user/hand/left/input/y/click"},
            {menu, "/user/hand/left/input/menu/click"},
            {click_l, "/user/hand/left/input/thumbstick/click"},
            {click_r, "/user/hand/right/input/thumbstick/click"},
        };
        // Quest controllers, and what Virtual Desktop and most runtimes present Pico ones as.
        suggest("/interaction_profiles/oculus/touch_controller", touch);
        // Pico's own profile, where the runtime offers it.
        if (has_pico_profile)
            suggest("/interaction_profiles/bytedance/pico4_controller", touch);
        // Anything else: at least Start and a button.
        suggest("/interaction_profiles/khr/simple_controller",
                {{btn_a, "/user/hand/right/input/select/click"},
                 {btn_b, "/user/hand/left/input/select/click"},
                 {menu, "/user/hand/left/input/menu/click"},
                 {haptic, "/user/hand/left/output/haptic"},
                 {haptic, "/user/hand/right/output/haptic"}});

        XrSessionActionSetsAttachInfo at{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
        at.countActionSets = 1;
        at.actionSets = &set;
        return check(xrAttachSessionActionSets(session, &at), "xrAttachSessionActionSets", error);
    }

    bool get_bool(XrAction a) {
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
        gi.action = a;
        XrActionStateBoolean st{XR_TYPE_ACTION_STATE_BOOLEAN};
        return XR_SUCCEEDED(xrGetActionStateBoolean(session, &gi, &st)) && st.isActive &&
               st.currentState;
    }
    float get_float(XrAction a) {
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
        gi.action = a;
        XrActionStateFloat st{XR_TYPE_ACTION_STATE_FLOAT};
        return (XR_SUCCEEDED(xrGetActionStateFloat(session, &gi, &st)) && st.isActive)
                   ? st.currentState
                   : 0.0f;
    }
    XrVector2f get_vec(XrAction a) {
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
        gi.action = a;
        XrActionStateVector2f st{XR_TYPE_ACTION_STATE_VECTOR2F};
        if (XR_SUCCEEDED(xrGetActionStateVector2f(session, &gi, &st)) && st.isActive)
            return st.currentState;
        return {0.0f, 0.0f};
    }

    void clear_pad() {
        ExternalPad& pad = external_pad(0);
        for (auto& v : pad.value) v.store(0.0f, std::memory_order_relaxed);
        buttons.store(0, std::memory_order_relaxed);
        for (bool& p : pressed) p = false;
    }

    // The game's vibration -> controllers. Runs once per headset frame while focused.
    void send_rumble() {
        float strength;
        unsigned ms;
        {
            std::lock_guard<std::mutex> lock(rumble_mutex);
            if (!rumble_new)
                return;
            rumble_new = false;
            strength = rumble_strength;
            ms = rumble_ms;
        }
        XrHapticActionInfo hi{XR_TYPE_HAPTIC_ACTION_INFO};
        hi.action = haptic;
        if (strength <= 0.0f || ms == 0) {
            xrStopHapticFeedback(session, &hi);
            return;
        }
        XrHapticVibration v{XR_TYPE_HAPTIC_VIBRATION};
        // These motors barely answer below a third of their range.
        v.amplitude = 0.35f + 0.65f * std::min(strength, 1.0f);
        v.duration = static_cast<XrDuration>(ms) * 1'000'000;
        v.frequency = XR_FREQUENCY_UNSPECIFIED;
        const XrResult r = xrApplyHapticFeedback(
            session, &hi, reinterpret_cast<const XrHapticBaseHeader*>(&v));
        if (!rumble_reported) {
            rumble_reported = true;
            std::printf("xr: vibration %s (%d)\n", XR_SUCCEEDED(r) ? "sent" : "refused",
                        static_cast<int>(r));
        }
    }
    bool rumble_reported = false;

    // Controllers -> pad. Runs once per headset frame while the session has focus.
    void read_controls(float dt) {
        XrActiveActionSet active{set, XR_NULL_PATH};
        XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
        sync.countActiveActionSets = 1;
        sync.activeActionSets = &active;
        if (XR_FAILED(xrSyncActions(session, &sync)))
            return;
        using dream::render::PadControl;
        ExternalPad& pad = external_pad(0);
        auto put = [&](PadControl c, float v) {
            pad.value[static_cast<unsigned>(c)].store(std::clamp(v, 0.0f, 1.0f),
                                                       std::memory_order_relaxed);
        };
        const XrVector2f s = get_vec(stick_l);
        constexpr float kDead = 0.15f;
        auto shape = [&](float v) { return v > kDead ? (v - kDead) / (1.0f - kDead) : 0.0f; };
        put(PadControl::StickRight, shape(s.x));
        put(PadControl::StickLeft, shape(-s.x));
        put(PadControl::StickUp, shape(s.y));
        put(PadControl::StickDown, shape(-s.y));
        put(PadControl::Right, s.x > 0.5f ? 1.0f : 0.0f);
        put(PadControl::Left, s.x < -0.5f ? 1.0f : 0.0f);
        put(PadControl::Up, s.y > 0.5f ? 1.0f : 0.0f);
        put(PadControl::Down, s.y < -0.5f ? 1.0f : 0.0f);
        const auto on = [&](XrAction action) { return get_bool(action) ? 1.0f : 0.0f; };
        const float now[kVrButtonCount] = {on(btn_a),         on(btn_b),         on(btn_x),
                                           on(btn_y),         get_float(trig_l), get_float(trig_r),
                                           get_float(grip_l), get_float(grip_r)};
        VrPadMix mix;
        unsigned mask = 0;
        {
            std::lock_guard<std::mutex> lock(layout_mutex);
            for (unsigned i = 0; i < kVrButtonCount; ++i) {
                mix.add(layout.to[i], now[i], pressed[i]);
                mask |= pressed[i] ? 1u << i : 0u;
            }
        }
        buttons.store(mask, std::memory_order_relaxed);
        for (unsigned i = 0; i < kPadControlCount; ++i)
            if (vr_pad_control(static_cast<PadControl>(i)))
                put(static_cast<PadControl>(i), mix.value[i]);
        // Left stick click: held, the menu; let go before that, Start.
        const bool click = get_bool(click_l);
        start_pulse = std::max(0.0f, start_pulse - dt);
        if (click && !click_was) {
            click_held = 0.0f;
            click_used = false;
        } else if (click) {
            click_held += dt;
        }
        if (click && !click_used && click_held >= 0.4f) {
            click_used = true;
            menu_press = true;
        }
        if (!click && click_was && !click_used)
            start_pulse = 0.1f;
        click_was = click;
        put(PadControl::Start, (get_bool(menu) || start_pulse > 0.0f) ? 1.0f : 0.0f);

        // The right hand moves the screen.
        const XrVector2f r = get_vec(stick_r);
        if (shown_world) {  // or, in the world, the player
            if (std::fabs(r.y) > 0.3f)
                *up = std::clamp(up->load() + r.y * dt * 0.8f, -kMaxUp, kMaxUp);
            if (std::fabs(r.x) > 0.3f)
                *back = std::clamp(back->load() + r.x * dt * 1.2f, -kMaxBack, kMaxBack);
        } else if (std::fabs(r.y) > 0.3f)
            *screen_width = std::clamp(screen_width->load() * (1.0f + r.y * dt), kMinWidth, kMaxWidth);
        if (!shown_world && std::fabs(r.x) > 0.3f)
            *distance = std::clamp(distance->load() + r.x * dt * 1.5f, kMinDistance, kMaxDistance);
        const bool rc = get_bool(click_r);
        if (rc && !recentre_was)
            centred = false;
        recentre_was = rc;
    }

    // The screen straight ahead of the head, level, at `distance`.
    void recentre(XrTime time) {
        XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
        if (XR_FAILED(xrLocateSpace(view, local, time, &loc)))
            return;
        const XrSpaceLocationFlags need =
            XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
        if ((loc.locationFlags & need) != need)
            return;
        const XrVector3f f = forward_of(loc.pose.orientation);
        const float yaw = std::atan2(-f.x, -f.z);
        head_pos = loc.pose.position;
        yaw_ = yaw;
        if (shown_world)
            *back = *up = 0.0f;
        centred = true;
    }
    XrVector3f head_pos{0, 0, 0};
    float yaw_ = 0.0f;

    void place_screen() {
        screen_pose.orientation = {0.0f, std::sin(yaw_ * 0.5f), 0.0f, std::cos(yaw_ * 0.5f)};
        screen_pose.position = ahead(*distance);
    }
    // `d` metres straight ahead of where the player was when the screen was centred.
    XrVector3f ahead(float d) const {
        return {head_pos.x - std::sin(yaw_) * d, head_pos.y, head_pos.z - std::cos(yaw_) * d};
    }

    // Where the player and the screen are: the frame thread's, copied for the game thread.
    struct Placed {
        float yaw = 0.0f;
        XrVector3f head{0, 0, 0}, screen{0, 0, -2.5f};
        bool ok = false;
    } placed;  // eye_mutex

    // Locates the eyes at a moment and expresses them in the window's own terms. Any thread.
    bool locate_eyes(XrTime display_time, const Placed& at, StereoEye out[2], Eyes& we) {
        const float yaw_ = at.yaw;
        const XrVector3f &head_pos = at.head, &screen_at = at.screen;
        XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO};
        li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        li.displayTime = display_time;
        li.space = local;
        XrViewState vs{XR_TYPE_VIEW_STATE};
        XrView views[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
        std::uint32_t n = 0;
        if (XR_FAILED(xrLocateViews(session, &li, &vs, 2, &n, views)) || n != 2)
            return false;
        const XrViewStateFlags need =
            XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
        if ((vs.viewStateFlags & need) != need)
            return false;
        float a;
        {
            std::lock_guard<std::mutex> lock(mail_mutex);
            a = aspect;
        }
        const float half_w = *screen_width * 0.5f, half_h = half_w / a;
        const float c = std::cos(yaw_), s = std::sin(yaw_);
        const float strength = std::clamp(depth->load(), 0.0f, 3.0f);
        for (int i = 0; i < 2; ++i) {
            const XrVector3f& p = views[i].pose.position;
            const float dx = p.x - screen_at.x, dy = p.y - screen_at.y, dz = p.z - screen_at.z;
            // The window's right is (cos, 0, -sin) of its yaw, and it faces (sin, 0, cos).
            const float right = dx * c - dz * s, back = dx * s + dz * c;
            out[i].x = strength * right / half_w;
            out[i].y = -strength * dy / half_h;
            // Never through the glass.
            out[i].r = std::max(0.2f, 1.0f + strength * (back / *distance - 1.0f));
        }
        for (int i = 0; i < 2; ++i) {
            const XrPosef& p = views[i].pose;
            const XrFovf& f = views[i].fov;
            const float raw[11] = {p.orientation.x, p.orientation.y, p.orientation.z,
                                   p.orientation.w, p.position.x,    p.position.y,
                                   p.position.z,    f.angleLeft,     f.angleRight,
                                   f.angleUp,       f.angleDown};
            std::copy_n(raw, 11, we.raw[i]);
            EyeView& v = we.view[i];
            const float dx = p.position.x - head_pos.x, dz = p.position.z - head_pos.z;
            v.x = dx * c - dz * s;
            v.y = p.position.y - head_pos.y + *up;
            v.z = dx * s + dz * c + *back;
            // The centring's yaw taken off the front of the orientation.
            const float hs = -std::sin(yaw_ * 0.5f), hc = std::cos(yaw_ * 0.5f);
            const XrQuaternionf& q = p.orientation;
            v.qx = hc * q.x + hs * q.z;
            v.qy = hc * q.y + hs * q.w;
            v.qz = hc * q.z - hs * q.x;
            v.qw = hc * q.w - hs * q.y;
            v.left = std::tan(f.angleLeft);
            v.right = std::tan(f.angleRight);
            v.up = std::tan(f.angleUp);
            v.down = std::tan(f.angleDown);
        }
        return true;
    }
    // For a game that draws at its own rate. The picture drawn from them is on the display about one
    // game frame and a bit after this headset frame, so that is the moment asked for. Frame thread.
    void place_eyes(XrTime display_time) {
        const Placed at{yaw_, head_pos, screen_pose.position, true};
        StereoEye out[2];
        Eyes we;
        const bool ok = locate_eyes(display_time + 22'000'000, at, out, we);
        std::lock_guard<std::mutex> lock(eye_mutex);
        placed = at;
        if (!ok)
            return;
        world_eyes = we;
        eyes[0] = out[0];
        eyes[1] = out[1];
        eyes_valid = true;
    }

    // The menu layer: a swapchain of the menu picture's own size, made again when that changes.
    // True while there is something to show. Frame thread.
    bool update_menu() {
        {
            std::lock_guard<std::mutex> lock(menu_mutex);
            if (!menu_shown) {
                menu_ready = false;  // the next one starts with a picture of its own
                return false;
            }
            if (!menu_fresh)
                return menu_ready;
            menu_fresh = false;
            menu_px.swap(menu_next);
            menu_w = menu_next_w;
            menu_h = menu_next_h;
        }
        if (!menu_chain || menu_w != menu_chain_w || menu_h != menu_chain_h) {
            menu_ready = false;
            if (menu_chain)
                xrDestroySwapchain(menu_chain);
            menu_chain = XR_NULL_HANDLE;
            std::string error;
            if (!make_swapchain(menu_w, menu_h, menu_chain, menu_images, error)) {
                std::printf("xr: no menu in the headset: %s\n", error.c_str());
                return false;
            }
            menu_chain_w = menu_w;
            menu_chain_h = menu_h;
        }
        const VkDeviceSize bytes = static_cast<VkDeviceSize>(menu_w) * menu_h * 4;
        if (!menu_staging.ensure(*ctx, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
            return menu_ready;
        if (mail_format == VK_FORMAT_B8G8R8A8_UNORM)
            for (auto& c : menu_px)
                c = (c & 0xFF00FF00u) | ((c >> 16) & 0xFFu) | ((c & 0xFFu) << 16);
        menu_staging.write(menu_px.data(), static_cast<std::size_t>(bytes));
        if (fill_image(menu_chain, menu_images, [&](VkCommandBuffer cmd, VkImage dst) {
                VkBufferImageCopy region{};
                region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                region.imageExtent = {menu_w, menu_h, 1};
                vkCmdCopyBufferToImage(cmd, menu_staging.handle(), dst,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            }))
            menu_ready = true;
        return menu_ready;
    }
    std::mutex menu_mutex;  // the next six
    bool menu_shown = false, menu_fresh = false;
    std::vector<std::uint32_t> menu_next;
    std::uint32_t menu_next_w = 0, menu_next_h = 0;
    // Frame thread.
    std::vector<std::uint32_t> menu_px;
    std::uint32_t menu_w = 0, menu_h = 0, menu_chain_w = 0, menu_chain_h = 0;
    XrSwapchain menu_chain = XR_NULL_HANDLE;
    std::vector<XrSwapchainImageVulkanKHR> menu_images;
    HostBuffer menu_staging;
    bool menu_ready = false;

    // Fills the next image of `chain`: `record` gets it in TRANSFER_DST_OPTIMAL. Frame thread.
    bool fill_image(XrSwapchain chain, const std::vector<XrSwapchainImageVulkanKHR>& images,
                    const std::function<void(VkCommandBuffer, VkImage)>& record) {
        VkDevice dev = ctx->device();
        std::uint32_t index = 0;
        XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        XrResult r;
        {
            std::lock_guard<std::mutex> lock(ctx->aux_queue_mutex());
            r = xrAcquireSwapchainImage(chain, &ai, &index);
        }
        bool ok = XR_SUCCEEDED(r);
        if (ok) {
            XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            wi.timeout = 100'000'000;  // 100 ms
            ok = XR_SUCCEEDED(xrWaitSwapchainImage(chain, &wi));
        }
        if (ok) {
            VkImage dst = images[index].image;
            vkResetCommandBuffer(xr_cmd, 0);
            VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            vkBeginCommandBuffer(xr_cmd, &bi);
            image_barrier(xr_cmd, dst, VK_IMAGE_LAYOUT_UNDEFINED,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            record(xr_cmd, dst);
            // Colour swapchain images go back to the runtime as colour attachments.
            image_barrier(xr_cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                          VK_PIPELINE_STAGE_TRANSFER_BIT,
                          VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
            vkEndCommandBuffer(xr_cmd);
            vkResetFences(dev, 1, &xr_fence);
            VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            si.commandBufferCount = 1;
            si.pCommandBuffers = &xr_cmd;
            {
                std::lock_guard<std::mutex> lock(ctx->aux_queue_mutex());
                vkQueueSubmit(ctx->aux_queue(), 1, &si, xr_fence);
            }
            vkWaitForFences(dev, 1, &xr_fence, VK_TRUE, 1'000'000'000ull);
        }
        if (XR_SUCCEEDED(r)) {
            XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            std::lock_guard<std::mutex> lock(ctx->aux_queue_mutex());
            ok = XR_SUCCEEDED(xrReleaseSwapchainImage(chain, &ri)) && ok;
        }
        return ok;
    }

    // Takes the newest picture due at `display` and copies it into a swapchain image. Frame thread.
    bool copy_latest(XrTime display, XrDuration period) {
        int s = -1;
        bool stereo = false, world = false;
        Eyes drawn_for;
        {
            std::lock_guard<std::mutex> lock(mail_mutex);
            for (int i = 0; i < kSlots; ++i) {
                const Slot& sl = slots[i];
                // One absurdly far ahead (the runtime's clock jumped) is not waited for.
                const bool due = sl.when == 0 || sl.when <= display + period / 2 ||
                                 sl.when > display + 200'000'000;
                if (sl.queued && due && (s < 0 || sl.seq > slots[s].seq))
                    s = i;
            }
            if (s >= 0) {
                for (Slot& sl : slots)
                    if (sl.queued && sl.seq < slots[s].seq)
                        sl.queued = false;
                slots[s].queued = false;
                shown_when = slots[s].when;
                reading = s;
                stereo = slots[s].stereo;
                world = slots[s].world;
                drawn_for = slots[s].eyes;
            }
            // Late: the game is sending pictures by the clock and this moment has none.
            if (shown_when != 0 && steady_ns() - timed_at < 50'000'000)
                ++(shown_when >= display - period / 2 ? hits : misses);
        }
        if (s < 0)
            return released_once;  // nothing new: the last released image stays up
        vkWaitForFences(ctx->device(), 1, &slots[s].fence, VK_TRUE, 1'000'000'000ull);

        if (fill_image(swapchain, sc_images, [&](VkCommandBuffer cmd, VkImage dst) {
            VkImageCopy region{};
            region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.extent = {stereo ? cell_w * 2 : cell_w, cell_h, 1};
            vkCmdCopyImage(cmd, slots[s].image.image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            })) {
            released_once = true;
            shown_stereo = stereo;
            shown_world = world;
            shown_eyes = drawn_for;
        }
        {
            std::lock_guard<std::mutex> lock(mail_mutex);
            reading = -1;
        }
        return released_once;
    }
    XrTime shown_when = 0;  // frame thread

    static std::int64_t steady_ns() {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
    }
    // The headset's rhythm, from the pictures it really asks for. Frame thread.
    void note_beat(const XrFrameState& fs) {
        const std::int64_t now = steady_ns();
        std::lock_guard<std::mutex> lock(eye_mutex);
        const std::int64_t step = fs.predictedDisplayTime - beat.display;
        const XrDuration p = fs.predictedDisplayPeriod;
        // The usual step: a runtime may ask for every other one. The median of the last nine.
        if (beat.display && step > p / 2 && step < p * 4)
            steps[step_count++ % kSteps] = step;
        std::int64_t period = p;
        if (step_count >= kSteps) {
            std::int64_t sorted[kSteps];
            std::copy_n(steps, kSteps, sorted);
            std::nth_element(sorted, sorted + kSteps / 2, sorted + kSteps);
            period = sorted[kSteps / 2];
        }
        const std::int64_t offset = fs.predictedDisplayTime - now;
        const bool jumped = std::abs(offset - beat.offset) > 30'000'000;
        beat.offset = jumped ? offset : beat.offset + (offset - beat.offset) / 16;
        beat.display = fs.predictedDisplayTime;
        beat.period = period;
        beat_at = now;
        const int hz = period > 0 ? static_cast<int>(1e9 / static_cast<double>(period) + 0.5) : 0;
        if (step_count >= kSteps && std::abs(hz - said_hz) > 1) {
            said_hz = hz;
            std::printf("xr: headset at %d Hz\n", hz);
        }
    }
    static constexpr unsigned kSteps = 9;
    std::int64_t steps[kSteps]{};
    unsigned step_count = 0;
    int said_hz = 0;
    HeadsetBeat beat;          // eye_mutex
    std::int64_t beat_at = 0;  // eye_mutex; steady clock

    void handle_events() {
        XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER};
        while (xrPollEvent(instance, &ev) == XR_SUCCESS) {
            if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                const auto& sc = reinterpret_cast<const XrEventDataSessionStateChanged&>(ev);
                switch (sc.state) {
                case XR_SESSION_STATE_READY: {
                    XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
                    bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    if (XR_SUCCEEDED(xrBeginSession(session, &bi))) {
                        running = true;
                        std::printf("xr: session running\n");
                    }
                    break;
                }
                case XR_SESSION_STATE_STOPPING:
                    xrEndSession(session);
                    running = false;
                    clear_pad();
                    break;
                case XR_SESSION_STATE_VISIBLE:
                    clear_pad();
                    break;
                case XR_SESSION_STATE_EXITING:
                case XR_SESSION_STATE_LOSS_PENDING:
                    running = false;
                    exit_requested = true;
                    quit = true;
                    clear_pad();
                    std::printf("xr: the headset ended the session\n");
                    break;
                default: break;
                }
                focused = sc.state == XR_SESSION_STATE_FOCUSED;
            } else if (ev.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {
                exit_requested = true;
                quit = true;
            }
            ev = {XR_TYPE_EVENT_DATA_BUFFER};
        }
    }
    bool focused = false;

    void loop() {
        auto last = std::chrono::steady_clock::now();
        while (!quit) {
            handle_events();
            if (quit)
                break;
            if (!running) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
            XrFrameWaitInfo wi{XR_TYPE_FRAME_WAIT_INFO};
            XrFrameState fs{XR_TYPE_FRAME_STATE};
            if (XR_FAILED(xrWaitFrame(session, &wi, &fs))) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }
            XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};
            {
                std::lock_guard<std::mutex> lock(ctx->aux_queue_mutex());
                xrBeginFrame(session, &bi);
            }
            note_beat(fs);
            const auto now = std::chrono::steady_clock::now();
            const float dt = std::chrono::duration<float>(now - last).count();
            last = now;
            if (focused) {
                read_controls(std::min(dt, 0.1f));
                send_rumble();
            }
            if (recentre_asked.exchange(false))
                centred = false;
            if (!centred)
                recentre(fs.predictedDisplayTime);

            if (centred) {
                place_screen();
                place_eyes(fs.predictedDisplayTime);
            }

            XrCompositionLayerQuad quads[2] = {{XR_TYPE_COMPOSITION_LAYER_QUAD},
                                               {XR_TYPE_COMPOSITION_LAYER_QUAD}};
            XrCompositionLayerQuad menu_quad{XR_TYPE_COMPOSITION_LAYER_QUAD};
            XrCompositionLayerProjection whole{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
            XrCompositionLayerProjectionView whole_views[2] = {
                {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},
                {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
            const XrCompositionLayerBaseHeader* layers[3] = {};
            std::uint32_t layer_count = 0;
            const bool picture = fs.shouldRender &&
                                 copy_latest(fs.predictedDisplayTime, fs.predictedDisplayPeriod) &&
                                 centred;
            if (picture && shown_world) {
                for (std::uint32_t i = 0; i < 2; ++i) {
                    const float* r = shown_eyes.raw[i];
                    XrCompositionLayerProjectionView& v = whole_views[i];
                    v.pose = {{r[0], r[1], r[2], r[3]}, {r[4], r[5], r[6]}};
                    v.fov = {r[7], r[8], r[9], r[10]};
                    v.subImage.swapchain = swapchain;
                    v.subImage.imageRect = {{static_cast<std::int32_t>(i * cell_w), 0},
                                            {static_cast<std::int32_t>(eye_w),
                                             static_cast<std::int32_t>(eye_h)}};
                }
                whole.space = local;
                whole.viewCount = 2;
                whole.views = whole_views;
                layers[layer_count++] =
                    reinterpret_cast<const XrCompositionLayerBaseHeader*>(&whole);
            } else if (picture) {
                float a;
                {
                    std::lock_guard<std::mutex> lock(mail_mutex);
                    a = aspect;
                }
                layer_count = shown_stereo ? 2 : 1;
                for (std::uint32_t i = 0; i < layer_count; ++i) {
                    XrCompositionLayerQuad& quad = quads[i];
                    quad.space = local;
                    quad.eyeVisibility = !shown_stereo ? XR_EYE_VISIBILITY_BOTH
                                         : i == 0      ? XR_EYE_VISIBILITY_LEFT
                                                       : XR_EYE_VISIBILITY_RIGHT;
                    quad.subImage.swapchain = swapchain;
                    quad.subImage.imageRect = {{static_cast<std::int32_t>(i * cell_w), 0},
                                               {static_cast<std::int32_t>(width),
                                                static_cast<std::int32_t>(height)}};
                    quad.pose = screen_pose;
                    quad.size = {*screen_width, *screen_width / a};
                    layers[i] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad);
                }
            }
            if (fs.shouldRender && centred && update_menu()) {
                // Nearer than the glass, where the fighters may stand out of it, and about 48
                // degrees high at any distance.
                const float d = std::min(*distance * 0.7f, 1.6f), h = d * 0.9f;
                menu_quad.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
                menu_quad.space = local;
                menu_quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
                menu_quad.subImage.swapchain = menu_chain;
                menu_quad.subImage.imageRect = {{0, 0},
                                                {static_cast<std::int32_t>(menu_chain_w),
                                                 static_cast<std::int32_t>(menu_chain_h)}};
                menu_quad.pose = screen_pose;
                menu_quad.pose.position = ahead(d);
                menu_quad.size = {h * static_cast<float>(menu_chain_w) /
                                      static_cast<float>(menu_chain_h),
                                  h};
                layers[layer_count++] =
                    reinterpret_cast<const XrCompositionLayerBaseHeader*>(&menu_quad);
            }
            XrFrameEndInfo ei{XR_TYPE_FRAME_END_INFO};
            ei.displayTime = fs.predictedDisplayTime;
            ei.environmentBlendMode = blend;
            ei.layerCount = layer_count;
            ei.layers = layers;
            std::lock_guard<std::mutex> lock(ctx->aux_queue_mutex());
            xrEndFrame(session, &ei);
        }
        clear_pad();
    }

    // Game thread.
    bool make_slot(Slot& sl) {
        if (!sl.image.create(*ctx, mail_format, {cell_w * 2, cell_h}, kMailUsage,
                             VK_IMAGE_ASPECT_COLOR_BIT))
            return false;
        VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cai.commandPool = game_pool;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(ctx->device(), &cai, &sl.cmd) != VK_SUCCESS)
            return false;
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        return vkCreateFence(ctx->device(), &fci, nullptr, &sl.fence) == VK_SUCCESS;
    }

    // Game thread: picks a slot to write, waits for its last use, opens its command buffer.
    int begin_publish() {
        int s = -1;
        {
            std::lock_guard<std::mutex> lock(mail_mutex);
            for (int i = 0; i < kSlots; ++i)
                if (slots[i].fence && !slots[i].queued && i != reading) {
                    s = i;
                    break;
                }
        }
        for (int i = 0; s < 0 && i < kSlots; ++i)
            if (!slots[i].fence) {
                if (!make_slot(slots[i]))
                    return -1;
                s = i;
            }
        if (s < 0)
            return -1;
        VkDevice dev = ctx->device();
        vkWaitForFences(dev, 1, &slots[s].fence, VK_TRUE, 1'000'000'000ull);
        vkResetFences(dev, 1, &slots[s].fence);
        vkResetCommandBuffer(slots[s].cmd, 0);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(slots[s].cmd, &bi);
        return s;
    }

    void publish_pair(VkImage left, VkImage right, std::uint32_t w, std::uint32_t h,
                      const Eyes* world, XrTime when);

    // Gives up on slot `s` after begin_publish(), still signalling its fence.
    void abort_publish(int s) {
        vkEndCommandBuffer(slots[s].cmd);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &slots[s].cmd;
        locked_submit(*ctx, 1, &si, slots[s].fence);
    }

    // Blits `src` (TRANSFER_SRC_OPTIMAL) into slot `s` and submits. With `right`, one eye each;
    // with `world` too, they are views of the world.
    void end_publish(int s, VkImage src, VkImage right, std::uint32_t w, std::uint32_t h,
                     const std::function<void(VkCommandBuffer)>& after_blit,
                     const Eyes* world = nullptr, XrTime when = 0) {
        const std::uint32_t to_w = world ? eye_w : width, to_h = world ? eye_h : height;
        VkCommandBuffer cmd = slots[s].cmd;
        VkImage dst = slots[s].image.image();
        image_barrier(cmd, dst, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[1] = {static_cast<std::int32_t>(w), static_cast<std::int32_t>(h), 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstOffsets[1] = {static_cast<std::int32_t>(to_w), static_cast<std::int32_t>(to_h), 1};
        vkCmdBlitImage(cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        if (right) {
            blit.dstOffsets[0].x = static_cast<std::int32_t>(cell_w);
            blit.dstOffsets[1].x = static_cast<std::int32_t>(cell_w + to_w);
            vkCmdBlitImage(cmd, right, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        }
        image_barrier(cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                      VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_MEMORY_READ_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
        if (after_blit)
            after_blit(cmd);
        vkEndCommandBuffer(cmd);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        locked_submit(*ctx, 1, &si, slots[s].fence);
        // The picture's shape in the headset: its own, or the display aspect a widescreen mode
        // asks for.
        const float da = present_options().display_aspect;
        std::lock_guard<std::mutex> lock(mail_mutex);
        if (!world)
            aspect = da > 0.0f ? da : (h ? static_cast<float>(w) / static_cast<float>(h) : 4.0f / 3.0f);
        slots[s].stereo = right != VK_NULL_HANDLE;
        slots[s].world = world != nullptr;
        if (world)
            slots[s].eyes = *world;
        if (when == 0)
            for (Slot& sl : slots) sl.queued = false;
        else
            timed_at = steady_ns();
        slots[s].when = when;
        slots[s].seq = ++seq;
        slots[s].queued = true;
    }

    void destroy() {
        quit = true;
        if (thread.joinable())
            thread.join();
        if (ctx && ctx->device()) {
            ctx->wait_idle();
            VkDevice dev = ctx->device();
            for (auto& sl : slots) {
                sl.image.destroy();
                sl.upload.destroy();
                sl.staging.destroy();
                if (sl.fence)
                    vkDestroyFence(dev, sl.fence, nullptr);
                sl.fence = VK_NULL_HANDLE;
            }
            menu_staging.destroy();
            if (xr_fence)
                vkDestroyFence(dev, xr_fence, nullptr);
            if (game_pool)
                vkDestroyCommandPool(dev, game_pool, nullptr);
            if (xr_pool)
                vkDestroyCommandPool(dev, xr_pool, nullptr);
            xr_fence = VK_NULL_HANDLE;
            game_pool = xr_pool = VK_NULL_HANDLE;
        }
        if (menu_chain)
            xrDestroySwapchain(menu_chain);
        if (swapchain)
            xrDestroySwapchain(swapchain);
        if (local)
            xrDestroySpace(local);
        if (view)
            xrDestroySpace(view);
        if (set)
            xrDestroyActionSet(set);
        if (session) {
            if (running)
                xrEndSession(session);
            xrDestroySession(session);
        }
        if (instance)
            xrDestroyInstance(instance);
        swapchain = menu_chain = XR_NULL_HANDLE;
        local = view = XR_NULL_HANDLE;
        set = XR_NULL_HANDLE;
        session = XR_NULL_HANDLE;
        instance = XR_NULL_HANDLE;
        running = false;
        ctx = nullptr;
    }
};

XrScreen::XrScreen() : m(std::make_unique<Impl>()) {}
XrScreen::~XrScreen() { stop(); }
bool XrScreen::compiled() noexcept { return true; }

bool XrScreen::init(std::string& error) {
    std::uint32_t count = 0;
    if (XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr))) {
        error = "no OpenXR runtime installed (set one active: Virtual Desktop, SteamVR, Meta...)";
        return false;
    }
    std::vector<XrExtensionProperties> props(count, {XR_TYPE_EXTENSION_PROPERTIES});
    xrEnumerateInstanceExtensionProperties(nullptr, count, &count, props.data());
    bool vulkan = false;
    for (const auto& p : props) {
        if (!std::strcmp(p.extensionName, XR_KHR_VULKAN_ENABLE_EXTENSION_NAME))
            vulkan = true;
        if (!std::strcmp(p.extensionName, "XR_BD_controller_interaction"))
            m->has_pico_profile = true;
    }
    if (!vulkan) {
        error = "the OpenXR runtime does not support Vulkan (XR_KHR_vulkan_enable)";
        return false;
    }
    std::vector<const char*> exts{XR_KHR_VULKAN_ENABLE_EXTENSION_NAME};
    if (m->has_pico_profile)
        exts.push_back("XR_BD_controller_interaction");

    XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
    std::snprintf(ci.applicationInfo.applicationName, sizeof ci.applicationInfo.applicationName,
                  "dreamcomp");
    ci.applicationInfo.applicationVersion = 1;
    std::snprintf(ci.applicationInfo.engineName, sizeof ci.applicationInfo.engineName,
                  "dream-recomp");
    ci.applicationInfo.apiVersion = XR_API_VERSION_1_0;
    ci.enabledExtensionCount = static_cast<std::uint32_t>(exts.size());
    ci.enabledExtensionNames = exts.data();
    if (!m->check(xrCreateInstance(&ci, &m->instance), "xrCreateInstance", error))
        return false;

    XrInstanceProperties ip{XR_TYPE_INSTANCE_PROPERTIES};
    if (XR_SUCCEEDED(xrGetInstanceProperties(m->instance, &ip))) {
        char v[64];
        std::snprintf(v, sizeof v, " %u.%u.%u", XR_VERSION_MAJOR(ip.runtimeVersion),
                      XR_VERSION_MINOR(ip.runtimeVersion), XR_VERSION_PATCH(ip.runtimeVersion));
        m->runtime = std::string(ip.runtimeName) + v;
    }

    XrSystemGetInfo sg{XR_TYPE_SYSTEM_GET_INFO};
    sg.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    const XrResult sr = xrGetSystem(m->instance, &sg, &m->system);
    if (XR_FAILED(sr)) {
        error = sr == XR_ERROR_FORM_FACTOR_UNAVAILABLE
                    ? "no headset connected to " + m->runtime
                    : (m->check(sr, "xrGetSystem", error), error);
        m->destroy();
        return false;
    }

    auto proc = [&](const char* name, PFN_xrVoidFunction* out) {
        return XR_SUCCEEDED(xrGetInstanceProcAddr(m->instance, name, out)) && *out;
    };
    if (!proc("xrGetVulkanInstanceExtensionsKHR",
              reinterpret_cast<PFN_xrVoidFunction*>(&m->get_instance_exts)) ||
        !proc("xrGetVulkanDeviceExtensionsKHR",
              reinterpret_cast<PFN_xrVoidFunction*>(&m->get_device_exts)) ||
        !proc("xrGetVulkanGraphicsDeviceKHR",
              reinterpret_cast<PFN_xrVoidFunction*>(&m->get_device)) ||
        !proc("xrGetVulkanGraphicsRequirementsKHR",
              reinterpret_cast<PFN_xrVoidFunction*>(&m->get_requirements))) {
        error = "the runtime lacks the XR_KHR_vulkan_enable functions";
        m->destroy();
        return false;
    }
    XrGraphicsRequirementsVulkanKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
    if (!m->check(m->get_requirements(m->instance, m->system, &req),
                  "xrGetVulkanGraphicsRequirementsKHR", error)) {
        m->destroy();
        return false;
    }

    auto read_list = [&](auto fn) {
        std::uint32_t n = 0;
        fn(m->instance, m->system, 0, &n, nullptr);
        std::string s(n, '\0');
        if (n)
            fn(m->instance, m->system, n, &n, s.data());
        if (!s.empty() && s.back() == '\0')
            s.pop_back();
        return split_spaces(s);
    };
    ContextHooks& hooks = context_hooks();
    hooks.instance_extensions = read_list(m->get_instance_exts);
    hooks.device_extensions = read_list(m->get_device_exts);
    hooks.second_queue = true;
    Impl* impl = m.get();
    hooks.physical_device = [impl](VkInstance vk) -> VkPhysicalDevice {
        VkPhysicalDevice d = VK_NULL_HANDLE;
        if (impl->instance && impl->get_device)
            impl->get_device(impl->instance, impl->system, vk, &d);
        return d;
    };
    std::printf("xr: %s, headset found\n", m->runtime.c_str());
    return true;
}

bool XrScreen::start(Context& ctx, std::uint32_t width, std::uint32_t height,
                     std::string& error) {
    Impl& x = *m;
    if (!x.instance) {
        error = "init() did not succeed";
        return false;
    }
    x.ctx = &ctx;
    // Two eyes side by side must fit an image; a larger render is scaled down into it.
    if (width > 4096) {
        height = static_cast<std::uint32_t>(static_cast<std::uint64_t>(height) * 4096 / width);
        width = 4096;
    }
    x.width = width;
    x.height = height;
    x.cell_w = width;
    x.cell_h = height;
    x.eye_w = x.eye_h = 0;
    if (allow_world) {
        std::uint32_t n = 0;
        XrViewConfigurationView vc[2] = {{XR_TYPE_VIEW_CONFIGURATION_VIEW},
                                         {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
        if (XR_SUCCEEDED(xrEnumerateViewConfigurationViews(
                x.instance, x.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &n, vc)) &&
            n == 2) {
            // Both eyes in one image.
            XrSystemProperties sp{XR_TYPE_SYSTEM_PROPERTIES};
            std::uint32_t most = 8192;
            if (XR_SUCCEEDED(xrGetSystemProperties(x.instance, x.system, &sp)) &&
                sp.graphicsProperties.maxSwapchainImageWidth)
                most = std::min(most, sp.graphicsProperties.maxSwapchainImageWidth);
            const float w = static_cast<float>(vc[0].recommendedImageRectWidth);
            const float h = static_cast<float>(vc[0].recommendedImageRectHeight);
            const float fit = std::min(1.0f, static_cast<float>(most / 2) / w);
            x.eye_w = static_cast<std::uint32_t>(w * fit);
            x.eye_h = static_cast<std::uint32_t>(h * fit);
            x.cell_w = std::max(x.cell_w, x.eye_w);
            x.cell_h = std::max(x.cell_h, x.eye_h);
        }
    }
    x.back = &back;
    x.up = &up;
    x.depth = &depth;
    x.distance = &distance;
    x.screen_width = &screen_width;

    XrGraphicsBindingVulkanKHR gb{XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR};
    gb.instance = ctx.instance();
    gb.physicalDevice = ctx.physical_device();
    gb.device = ctx.device();
    gb.queueFamilyIndex = ctx.queue_family();
    gb.queueIndex = ctx.aux_queue_index();
    XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO};
    sci.next = &gb;
    sci.systemId = x.system;
    if (!x.check(xrCreateSession(x.instance, &sci, &x.session), "xrCreateSession", error))
        return false;

    XrReferenceSpaceCreateInfo rs{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    rs.poseInReferenceSpace.orientation.w = 1.0f;
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    if (!x.check(xrCreateReferenceSpace(x.session, &rs, &x.local), "local space", error))
        return false;
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    if (!x.check(xrCreateReferenceSpace(x.session, &rs, &x.view), "view space", error))
        return false;

    std::uint32_t nb = 0;
    xrEnumerateEnvironmentBlendModes(x.instance, x.system,
                                     XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &nb, nullptr);
    std::vector<XrEnvironmentBlendMode> modes(nb);
    if (nb)
        xrEnumerateEnvironmentBlendModes(x.instance, x.system,
                                         XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, nb, &nb,
                                         modes.data());
    if (!modes.empty())
        x.blend = modes[0];

    // An sRGB swapchain, so the compositor reads the game's (gamma-encoded) bytes as what they
    // are; the copy into it is bit-exact from a UNORM image with the same channel order.
    std::uint32_t nf = 0;
    xrEnumerateSwapchainFormats(x.session, 0, &nf, nullptr);
    std::vector<std::int64_t> formats(nf);
    xrEnumerateSwapchainFormats(x.session, nf, &nf, formats.data());
    VkFormat chosen = VK_FORMAT_UNDEFINED;
    for (VkFormat want : {VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_B8G8R8A8_SRGB,
                          VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM}) {
        if (std::find(formats.begin(), formats.end(), static_cast<std::int64_t>(want)) !=
            formats.end()) {
            chosen = want;
            break;
        }
    }
    if (chosen == VK_FORMAT_UNDEFINED) {
        error = "the runtime offers no 8-bit RGBA swapchain format";
        return false;
    }
    x.mail_format = unorm_twin(chosen);

    x.sc_format = chosen;
    if (!x.make_swapchain(x.cell_w * 2, x.cell_h, x.swapchain, x.sc_images, error))
        return false;

    // Vulkan side: the mailbox, and a command pool for each thread.
    VkDevice dev = ctx.device();
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = ctx.queue_family();
    vkCreateCommandPool(dev, &pci, nullptr, &x.game_pool);
    vkCreateCommandPool(dev, &pci, nullptr, &x.xr_pool);
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (int i = 0; i < kFirstSlots; ++i)
        if (!x.make_slot(x.slots[i])) {
            error = "cannot create the headset's frame images";
            return false;
        }
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = x.xr_pool;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    vkAllocateCommandBuffers(dev, &cai, &x.xr_cmd);
    vkCreateFence(dev, &fci, nullptr, &x.xr_fence);

    if (!x.make_actions(error))
        return false;

    std::printf("xr: screen %ux%u, %s queue, blend mode %d\n", width, height,
                ctx.aux_queue_index() ? "own" : "shared", static_cast<int>(x.blend));
    x.quit = false;
    x.thread = std::thread([&x] { x.loop(); });
    return true;
}

void XrScreen::stop() {
    if (m)
        m->destroy();
}

void XrScreen::publish_image(VkImage image, VkImageLayout layout, std::uint32_t w,
                             std::uint32_t h, std::int64_t when) {
    Impl& x = *m;
    if (!x.ctx || !x.session || !image)
        return;
    const int s = x.begin_publish();
    if (s < 0)
        return;
    VkCommandBuffer cmd = x.slots[s].cmd;
    const bool sampled = layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    // After the render pass that drew it.
    image_barrier(cmd, image, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                  VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                  VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                      VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT);
    x.end_publish(s, image, VK_NULL_HANDLE, w, h, [&](VkCommandBuffer c) {
        // Back as it was, and nothing submitted later (the next render, the window's draw)
        // starts before the blit has read it.
        image_barrier(c, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                      sampled ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                              : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                      0,
                      VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                          VK_ACCESS_TRANSFER_READ_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    }, nullptr, when);
}

bool XrScreen::beat(HeadsetBeat& out) const {
    std::lock_guard<std::mutex> lock(m->eye_mutex);
    if (!m->eyes_valid || m->step_count < Impl::kSteps ||
        Impl::steady_ns() - m->beat_at > 200'000'000)
        return false;
    out = m->beat;
    return true;
}

bool XrScreen::eyes_at(std::int64_t display, StereoEye out[2], Eyes& world) const {
    Impl::Placed at;
    {
        std::lock_guard<std::mutex> lock(m->eye_mutex);
        at = m->placed;
    }
    return at.ok && m->locate_eyes(display, at, out, world);
}

void XrScreen::picture_count(std::uint64_t& in_time, std::uint64_t& late) const {
    std::lock_guard<std::mutex> lock(m->mail_mutex);
    in_time = m->hits;
    late = m->misses;
}

bool XrScreen::eye_views(StereoEye out[2]) const {
    std::lock_guard<std::mutex> lock(m->eye_mutex);
    if (!m->eyes_valid)
        return false;
    out[0] = m->eyes[0];
    out[1] = m->eyes[1];
    return true;
}

void XrScreen::rumble(float strength, unsigned ms) {
    std::lock_guard<std::mutex> lock(m->rumble_mutex);
    m->rumble_strength = strength;
    m->rumble_ms = ms;
    m->rumble_new = true;
}

void XrScreen::publish_menu(const std::uint32_t* rgba, std::uint32_t w, std::uint32_t h) {
    if (!rgba || !w || !h)
        return;
    std::lock_guard<std::mutex> lock(m->menu_mutex);
    m->menu_next.assign(rgba, rgba + static_cast<std::size_t>(w) * h);
    m->menu_next_w = w;
    m->menu_next_h = h;
    m->menu_fresh = m->menu_shown = true;
}

void XrScreen::hide_menu() {
    std::lock_guard<std::mutex> lock(m->menu_mutex);
    m->menu_shown = m->menu_fresh = false;
}

bool XrScreen::take_menu_press() { return m->menu_press.exchange(false); }
void XrScreen::set_layout(const VrPadLayout& layout) {
    std::lock_guard<std::mutex> lock(m->layout_mutex);
    m->layout = layout;
}
unsigned XrScreen::buttons() const { return m->buttons.load(std::memory_order_relaxed); }
void XrScreen::recentre() { m->recentre_asked = true; }

void XrScreen::publish_stereo(VkImage left, VkImage right, std::uint32_t w, std::uint32_t h,
                              std::int64_t when) {
    m->publish_pair(left, right, w, h, nullptr, when);
}

void XrScreen::publish_world(VkImage left, VkImage right, std::uint32_t w, std::uint32_t h,
                             const Eyes& eyes, std::int64_t when) {
    if (m->eye_w)
        m->publish_pair(left, right, w, h, &eyes, when);
}

std::uint32_t XrScreen::eye_width() const noexcept { return m->eye_w; }
std::uint32_t XrScreen::eye_height() const noexcept { return m->eye_h; }
bool XrScreen::world_eyes(Eyes& out) const {
    std::lock_guard<std::mutex> lock(m->eye_mutex);
    if (!m->eyes_valid)
        return false;
    out = m->world_eyes;
    return true;
}

void XrScreen::Impl::publish_pair(VkImage left, VkImage right, std::uint32_t w, std::uint32_t h,
                                  const Eyes* world, XrTime when) {
    Impl& x = *this;
    if (!x.ctx || !x.session || !left || !right)
        return;
    const int s = x.begin_publish();
    if (s < 0)
        return;
    for (VkImage image : {left, right})
        image_barrier(x.slots[s].cmd, image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                      VK_ACCESS_TRANSFER_READ_BIT,
                      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT);
    x.end_publish(s, left, right, w, h, [&](VkCommandBuffer c) {
        for (VkImage image : {left, right})
            image_barrier(c, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0,
                          VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                              VK_ACCESS_TRANSFER_READ_BIT,
                          VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    }, world, when);
}

void XrScreen::publish_pixels(const std::uint32_t* rgba, std::uint32_t w, std::uint32_t h) {
    Impl& x = *m;
    if (!x.ctx || !x.session || !rgba || !w || !h)
        return;
    const int s = x.begin_publish();
    if (s < 0)
        return;
    Impl::Slot& sl = x.slots[s];
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(w) * h * 4;
    if (!sl.staging.ensure(*x.ctx, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
        x.abort_publish(s);
        return;
    }
    sl.staging.write(rgba, static_cast<std::size_t>(bytes));
    if (sl.up_w != w || sl.up_h != h) {
        sl.upload.destroy();
        if (!sl.upload.create(*x.ctx, VK_FORMAT_R8G8B8A8_UNORM, {w, h},
                              kMailUsage,
                              VK_IMAGE_ASPECT_COLOR_BIT)) {
            sl.up_w = sl.up_h = 0;
            x.abort_publish(s);
            return;
        }
        sl.up_w = w;
        sl.up_h = h;
    }
    VkCommandBuffer cmd = sl.cmd;
    image_barrier(cmd, sl.upload.image(), VK_IMAGE_LAYOUT_UNDEFINED,
                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                  VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {w, h, 1};
    vkCmdCopyBufferToImage(cmd, sl.staging.handle(), sl.upload.image(),
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    image_barrier(cmd, sl.upload.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                  VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                  VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT);
    x.end_publish(s, sl.upload.image(), VK_NULL_HANDLE, w, h, {});
}

std::string XrScreen::runtime_name() const { return m ? m->runtime : std::string(); }
bool XrScreen::exit_requested() const noexcept { return m && m->exit_requested; }

}  // namespace dream::render::vk

#endif
