// Texture dumping and replacement packs (dreamcomp). Device-independent: the Vulkan texture cache
// asks this layer, on every decode, whether a texture should be written out or swapped for an
// image from a pack, and nothing here knows about Vulkan.
//
// A texture's identity is a content hash, not the cache key. The cache key holds the texture's
// address in video memory, and a title that streams reloads the same art at different addresses;
// a pack keyed by address would work on one screen and fall apart on the next. The hash is taken
// over the raw video-memory bytes the decoder reads (plus the palette colours an indexed texture
// actually uses, and the codebook of a compressed one), never over decoded pixels, so fixing a
// decoder bug can never silently invalidate a pack.
//
// The scheme is versioned (kTextureHashVersion). Packs depend on it for ever: change it only by
// adding a new version, never by editing version 1. docs/TEXTURE-PACKS.md in dreamcomp is the
// specification.
#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "dream/render/png.h"
#include "dream/render/texture.h"

namespace dream::render {

constexpr std::uint32_t kTextureHashVersion = 1;

// XXH64 with the given seed, written from the published algorithm description.
std::uint64_t xxh64(const void* data, std::size_t size, std::uint64_t seed = 0);

// The byte string version 1 hashes (see docs/TEXTURE-PACKS.md). Empty when the texture would read
// outside video memory, which is also when the decoder refuses it.
std::vector<std::uint8_t> texture_hash_input(const TextureInfo& info, const std::uint8_t* vram,
                                             std::size_t vram_size, const std::uint32_t* palette);
// XXH64 (seed 0) of texture_hash_input. False when there is nothing to hash.
bool texture_hash(const TextureInfo& info, const std::uint8_t* vram, std::size_t vram_size,
                  const std::uint32_t* palette, std::uint64_t& out);

// "1555", "565", "4444", "yuv422", "bump", "pal4", "pal8", prefixed "vq" when compressed and
// suffixed "mm" when mipmapped: "vq565mm".
std::string texture_format_name(const TextureInfo& info);
// "<w>x<h>_<format>_<16 hex digits>.png". Only the hash after the last underscore identifies the
// texture; the rest is for the person editing the pack.
std::string texture_file_name(const TextureInfo& info, std::uint64_t hash);
// The hash a pack file stands for, read from the 16 hex digits between the last '_' and ".png".
bool parse_texture_file_name(const std::string& file_name, std::uint64_t& hash);

// XXH32 with the given seed, written from the published algorithm description. Streaming two
// pieces is the same as hashing their concatenation, so there is no streaming form.
std::uint32_t xxh32(const void* data, std::size_t size, std::uint32_t seed = 0);

// The names Flycast gives the same texture (its custom texture packs: `<up to 8 hex digits>.png`
// or `.jpg`), in the order Flycast looks them up: the current hash, the older one for compressed
// textures, the oldest one. Written from core/rend/TexCache.cpp, ComputeHash() (GPL-2.0, ADR 1).
// `palette_ram` is palette memory as the guest wrote it, not unpacked. False when the texture has
// none (outside video memory, or a stride texture, whose size needs a register not kept here).
struct FlycastHashes {
    std::uint32_t current = 0, old_vq = 0, oldest = 0;
};
bool flycast_hashes(std::uint32_t tcw, const TextureInfo& info, const std::uint8_t* vram,
                    std::size_t vram_size, const std::uint32_t* palette_ram, FlycastHashes& out);
// The hash a Flycast pack file stands for: a name that is nothing but 1 to 8 hex digits, then
// .png, .jpg or .jpeg.
bool parse_flycast_file_name(const std::string& file_name, std::uint32_t& hash);

// What the texture cache consults on every decode. Inactive (and free) unless a pack or a dump
// directory has been given.
//
// A pack may hold files of its own naming, files named by Flycast, or both. Flycast's are often
// thousands of large JPEGs, so with `background` set images are decoded by worker threads and the
// caller shows the original until its image is ready.
class TextureReplacer {
public:
    TextureReplacer() = default;
    ~TextureReplacer();
    TextureReplacer(const TextureReplacer&) = delete;
    TextureReplacer& operator=(const TextureReplacer&) = delete;

    // Indexes every `*_<hash>.png` and every Flycast-named image under `dir`, recursively, once:
    // lookups never touch the file system afterwards. Returns false (with a message) when the
    // directory cannot be read.
    bool open_pack(const std::filesystem::path& dir, std::string* error = nullptr);
    // How many files open_pack would use, without keeping anything: for a settings screen.
    static std::size_t count_pack(const std::filesystem::path& dir);
    // Each distinct texture is written to `dir` once, as an RGBA PNG of its top level. Files
    // already there (from an earlier run) are not written again.
    bool set_dump_dir(const std::filesystem::path& dir, std::string* error = nullptr);

    bool active() const noexcept { return replacing() || dumping(); }
    bool replacing() const noexcept { return !files_.empty(); }
    bool dumping() const noexcept { return !dump_dir_.empty(); }
    bool has_own() const noexcept { return !index_.empty(); }
    bool has_flycast() const noexcept { return !flycast_.empty(); }
    std::size_t pack_size() const noexcept { return files_.size(); }
    std::size_t flycast_size() const noexcept { return flycast_.size(); }

    // The pack's file for a texture, or -1. dreamcomp's own name wins over a Flycast one.
    int locate(std::uint64_t hash) const;
    int locate(const FlycastHashes& hashes) const;
    // The image of a file locate() gave, or null: it cannot be read (reported once), or, with
    // `background`, it is not decoded yet, and then `waiting` is set and collect() will tell.
    // The pointer is good until the next call.
    const png::Image* image(int file, const TextureInfo& info, bool& waiting);
    // locate() and image() in one, never in the background.
    const png::Image* find(const TextureInfo& info, std::uint64_t hash);

    // Takes over what the workers finished, stopping after `max_bytes` of pixels so one frame
    // does not upload a whole stage. True when anything finished; ask settled() which.
    bool collect(std::size_t max_bytes);
    bool settled(int file) const;
    bool background = false;

    // Writes `pixels` (the decoded top level) unless this hash was dumped before.
    void dump(const TextureInfo& info, std::uint64_t hash, const std::vector<std::uint32_t>& pixels);

    // Run statistics, for the end-of-run report.
    std::uint32_t replaced = 0;        // decodes served from the pack
    std::uint32_t replace_failed = 0;  // pack files that would not load
    std::uint32_t dumped = 0;          // files written
    double hash_ms = 0, load_ms = 0, dump_ms = 0;
    std::uint64_t hashed = 0;

    // Bytes of decoded replacement images kept in memory. Beyond it the ones used longest ago are
    // dropped, and loaded again if the cache asks (after a palette change, say).
    std::size_t retain_budget = std::size_t{1} << 30;

private:
    enum class State { Idle, Queued, Ready, Failed };
    struct File {
        std::filesystem::path path;
        bool flycast = false;
        State state = State::Idle;
        png::Image image;
        std::uint64_t used = 0;
        bool shape_checked = false;
    };
    struct Done {
        int file = -1;
        bool ok = false;
        double ms = 0;
        png::Image image;
        std::string error;
    };
    static Done decode(int file, const std::filesystem::path& path, bool flycast);
    void settle(Done&& done);
    void work();

    std::vector<File> files_;
    std::unordered_map<std::uint64_t, int> index_;
    std::unordered_map<std::uint32_t, int> flycast_;
    std::size_t retained_bytes_ = 0;
    std::uint64_t clock_ = 0;

    struct Job {
        int file;
        std::filesystem::path path;
        bool flycast;
    };
    // Shared with the workers, under mutex_. Everything else belongs to the calling thread.
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    std::deque<Done> done_;
    bool stop_ = false;
    std::vector<std::thread> workers_;

    std::filesystem::path dump_dir_;
    std::unordered_set<std::uint64_t> dumped_;
};

}  // namespace dream::render
