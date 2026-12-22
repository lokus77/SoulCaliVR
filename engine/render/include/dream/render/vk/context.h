// Vulkan device setup (WP2.3). Deliberately small and explicit rather than a port of Flycast's
// context: this is the layer where the three host platforms differ, and the differences are worth
// reading. macOS has no native Vulkan, so the loader talks to MoltenVK, which is a "portability"
// driver: the instance must opt in through VK_KHR_portability_enumeration or the loader will not
// enumerate it at all, and the device must enable VK_KHR_portability_subset.
#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

namespace dream::render::vk {

// What the renderer can do on this machine. Feature support is a property of the GPU, not of the
// operating system: the per-pixel transparency path needs fragment stores and atomics, which a
// weak or old device may lack, and then the per-strip fallback is used instead.
struct DeviceCapabilities {
    bool fragment_stores_and_atomics = false;  // per-pixel order-independent transparency
    bool fragment_shader_interlock = false;    // ordered per-pixel access without a sort pass
    bool independent_blend = false;
    bool sampler_anisotropy = false;
    // VK_KHR_external_memory_win32 + VK_KHR_win32_keyed_mutex enabled: images can be shared with
    // D3D11 (dreamcomp, DxgiPresenter).
    bool win32_interop = false;
    std::uint32_t max_texture_size = 0;
    std::string device_name;
};

// Requirements another API places on the context (dreamcomp; OpenXR's XR_KHR_vulkan_enable is
// the user): extra instance and device extensions, the physical device to use, and a second queue
// in the graphics family. Process-wide and read by Context::create(), so whoever needs them fills
// them in before the window is created. Empty means the context's own choices.
struct ContextHooks {
    std::vector<std::string> instance_extensions;
    std::vector<std::string> device_extensions;
    std::function<VkPhysicalDevice(VkInstance)> physical_device;
    bool second_queue = false;
};
ContextHooks& context_hooks();

class Context {
public:
    Context() = default;
    ~Context();
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    // Creates the instance, picks a device, and creates the logical device and queue.
    // `surface_extensions` come from the window (SDL3 supplies them); an empty list makes a
    // headless context, which is what a future screenshot mode would use. Returns false and fills
    // error() rather than throwing: no usable GPU is an ordinary outcome on a build machine.
    bool create(const std::vector<const char*>& surface_extensions, bool want_validation);
    void destroy();

    VkInstance instance() const noexcept { return instance_; }
    VkPhysicalDevice physical_device() const noexcept { return physical_; }
    VkDevice device() const noexcept { return device_; }
    VkQueue queue() const noexcept { return queue_; }
    // Submissions to queue() from more than one thread hold this (dreamcomp).
    std::mutex& queue_mutex() const noexcept { return queue_mutex_; }
    // vkDeviceWaitIdle holding both queue mutexes, which the specification requires once another
    // thread submits to the second queue (dreamcomp).
    void wait_idle() const {
        std::scoped_lock lock(queue_mutex_, aux_mutex_);
        vkDeviceWaitIdle(device_);
    }
    // The second queue ContextHooks::second_queue asked for, or queue() itself where the family
    // has only one; aux_queue_mutex() is then queue_mutex(). aux_queue_index() is its index in
    // queue_family().
    VkQueue aux_queue() const noexcept { return aux_queue_ ? aux_queue_ : queue_; }
    std::mutex& aux_queue_mutex() const noexcept { return aux_queue_ ? aux_mutex_ : queue_mutex_; }
    std::uint32_t aux_queue_index() const noexcept { return aux_queue_ ? 1u : 0u; }
    std::uint32_t queue_family() const noexcept { return queue_family_; }
    const DeviceCapabilities& caps() const noexcept { return caps_; }
    const std::string& error() const noexcept { return error_; }

private:
    bool pick_device();

    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    VkQueue aux_queue_ = VK_NULL_HANDLE;
    mutable std::mutex queue_mutex_, aux_mutex_;
    VkDebugUtilsMessengerEXT debug_ = VK_NULL_HANDLE;
    std::uint32_t queue_family_ = 0;
    DeviceCapabilities caps_;
    std::string error_;
};

// vkQueueSubmit on the context's main queue, holding queue_mutex() (dreamcomp).
inline VkResult locked_submit(const Context& c, std::uint32_t count, const VkSubmitInfo* si,
                              VkFence fence) {
    std::lock_guard<std::mutex> lock(c.queue_mutex());
    return vkQueueSubmit(c.queue(), count, si, fence);
}

}  // namespace dream::render::vk
