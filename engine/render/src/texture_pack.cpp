// See texture_pack.h. The hash scheme is specified in dreamcomp's docs/TEXTURE-PACKS.md; any
// change to what texture_hash_input produces for an existing texture breaks every pack made with
// it, so version 1 is frozen.
#include "dream/render/texture_pack.h"

#include "dream/render/image_file.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>
#include <cstring>

namespace dream::render {

namespace {

using u8 = std::uint8_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

constexpr u64 kP1 = 0x9E3779B185EBCA87ull;
constexpr u64 kP2 = 0xC2B2AE3D27D4EB4Full;
constexpr u64 kP3 = 0x165667B19E3779F9ull;
constexpr u64 kP4 = 0x85EBCA77C2B2AE63ull;
constexpr u64 kP5 = 0x27D4EB2F165667C5ull;

constexpr u64 rotl(u64 x, int r) {
    return (x << r) | (x >> (64 - r));
}
u64 read64(const u8* p) {
    u64 v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}
u32 read32(const u8* p) {
    return u32{p[0]} | (u32{p[1]} << 8) | (u32{p[2]} << 16) | (u32{p[3]} << 24);
}
u64 xxh_round(u64 acc, u64 input) {
    acc += input * kP2;
    acc = rotl(acc, 31);
    return acc * kP1;
}
u64 xxh_merge(u64 acc, u64 val) {
    acc ^= xxh_round(0, val);
    return acc * kP1 + kP4;
}

void put32(std::vector<u8>& v, u32 x) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<u8>(x >> (8 * i)));
}

// Where the base level of a mipmapped texture starts, in bytes from its address (after the
// codebook for a compressed one). This must stay identical to mipmap_base_offset in texture.cpp:
// the hash covers exactly the bytes the decoder reads. The unit tests check the two agree.
u32 base_level_offset(const TextureInfo& info) {
    if (!info.mipmapped)
        return 0;
    u32 texels = 0;
    for (u32 size = 1; size < info.width; size <<= 1) texels += size * size;
    if (info.vq)
        return texels / 4u + 1u;
    const u32 bpp = info.format == PixelFormat::Palette4   ? 4u
                    : info.format == PixelFormat::Palette8 ? 8u
                                                           : 16u;
    return (texels + 3u) * bpp / 8u;
}

double ms_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0)
        .count();
}

}  // namespace

std::uint64_t xxh64(const void* data, std::size_t size, std::uint64_t seed) {
    const u8* p = static_cast<const u8*>(data);
    const u8* const end = p + size;
    u64 h;
    if (size >= 32) {
        u64 v1 = seed + kP1 + kP2, v2 = seed + kP2, v3 = seed, v4 = seed - kP1;
        const u8* const limit = end - 32;
        do {
            v1 = xxh_round(v1, read64(p));
            v2 = xxh_round(v2, read64(p + 8));
            v3 = xxh_round(v3, read64(p + 16));
            v4 = xxh_round(v4, read64(p + 24));
            p += 32;
        } while (p <= limit);
        h = rotl(v1, 1) + rotl(v2, 7) + rotl(v3, 12) + rotl(v4, 18);
        h = xxh_merge(h, v1);
        h = xxh_merge(h, v2);
        h = xxh_merge(h, v3);
        h = xxh_merge(h, v4);
    } else {
        h = seed + kP5;
    }
    h += static_cast<u64>(size);
    while (p + 8 <= end) {
        h ^= xxh_round(0, read64(p));
        h = rotl(h, 27) * kP1 + kP4;
        p += 8;
    }
    if (p + 4 <= end) {
        h ^= static_cast<u64>(read32(p)) * kP1;
        h = rotl(h, 23) * kP2 + kP3;
        p += 4;
    }
    while (p < end) {
        h ^= static_cast<u64>(*p) * kP5;
        h = rotl(h, 11) * kP1;
        ++p;
    }
    h ^= h >> 33;
    h *= kP2;
    h ^= h >> 29;
    h *= kP3;
    h ^= h >> 32;
    return h;
}

std::uint32_t xxh32(const void* data, std::size_t size, std::uint32_t seed) {
    constexpr u32 k1 = 2654435761u, k2 = 2246822519u, k3 = 3266489917u, k4 = 668265263u,
                  k5 = 374761393u;
    const auto rot = [](u32 v, int n) { return (v << n) | (v >> (32 - n)); };
    const u8* p = static_cast<const u8*>(data);
    const u8* const end = p + size;
    u32 h;
    if (size >= 16) {
        u32 v[4] = {seed + k1 + k2, seed + k2, seed, seed - k1};
        for (; p + 16 <= end; p += 16)
            for (int i = 0; i < 4; ++i) v[i] = rot(v[i] + read32(p + i * 4) * k2, 13) * k1;
        h = rot(v[0], 1) + rot(v[1], 7) + rot(v[2], 12) + rot(v[3], 18);
    } else {
        h = seed + k5;
    }
    h += static_cast<u32>(size);
    for (; p + 4 <= end; p += 4) h = rot(h + read32(p) * k3, 17) * k4;
    for (; p < end; ++p) h = rot(h + *p * k5, 11) * k1;
    h ^= h >> 15;
    h *= k2;
    h ^= h >> 13;
    h *= k3;
    h ^= h >> 16;
    return h;
}

bool flycast_hashes(std::uint32_t tcw, const TextureInfo& info, const std::uint8_t* vram,
                    std::size_t vram_size, const std::uint32_t* palette_ram, FlycastHashes& out) {
    constexpr u32 kSeed = 7, kCodebook = 256u * 8u;
    out = FlycastHashes{};
    if (!vram || info.format == PixelFormat::Reserved || (info.stride && !info.twiddled))
        return false;
    const u32 w = info.width, h = info.height;
    const u32 bpp = info.format == PixelFormat::Palette4   ? 4u
                    : info.format == PixelFormat::Palette8 ? 8u
                                                           : 16u;
    // Flycast clears the bits the hardware ignores before it folds the control word in. Ours to
    // match: bit 31 mipmapped, 30 VQ, 29-27 format, 26 scan order, 25 stride.
    const bool mip = info.mipmapped && info.twiddled;
    if (!info.indexed() && info.twiddled)
        tcw &= ~((1u << 26) | (1u << 25));
    if (!mip)
        tcw &= ~(1u << 31);
    const u32 kind = tcw & (info.indexed() ? 0xF8000000u : 0xFC000000u);

    // The levels below the top one come first (Flycast's VQMipPoint and OtherMipPoint).
    u32 below = 0;
    if (mip)
        for (u32 size = 1; size < w; size <<= 1) below += size * size;
    u32 data = info.address, bytes;
    if (info.vq) {
        data += kCodebook + (mip ? below / 4u + 1u : 0u);
        bytes = w * h / 4u;
    } else {
        data += mip ? (below + 3u) * bpp / 8u : 0u;
        bytes = w * h * bpp / 8u;
    }
    if (static_cast<std::size_t>(data) + bytes > vram_size)
        return false;
    u32 palette = 0;
    if (info.indexed()) {
        if (!palette_ram)
            return false;
        const u32 entries = info.format == PixelFormat::Palette4 ? 16u : 256u;
        palette = xxh32(palette_ram + info.palette_base, entries * 4u, kSeed);
    }
    if (info.vq) {
        std::vector<u8> both(vram + info.address, vram + info.address + kCodebook);
        both.insert(both.end(), vram + data, vram + data + bytes);
        out.current = xxh32(both.data(), both.size(), kSeed) ^ palette ^ kind;
        // Flycast's first scheme got the size of compressed textures wrong; packs still use it.
        out.oldest = xxh32(vram + data - kCodebook, w * h / 8u, kSeed) ^ palette;
        out.old_vq = out.oldest ^ kind;
    } else {
        out.oldest = xxh32(vram + data, bytes, kSeed) ^ palette;
        out.current = out.oldest ^ kind;
    }
    return true;
}

std::vector<std::uint8_t> texture_hash_input(const TextureInfo& info, const std::uint8_t* vram,
                                             std::size_t vram_size, const std::uint32_t* palette) {
    std::vector<u8> out;
    if (!vram || info.format == PixelFormat::Reserved)
        return out;
    const u32 w = info.width, h = info.height;
    const auto in_range = [&](u32 offset, u32 bytes) {
        return static_cast<std::size_t>(offset) + bytes <= vram_size;
    };

    // Header: what kind of texture this is, so the same bytes read as two different formats
    // never collide.
    const u32 flags = (static_cast<u32>(info.format) & 7u) | (info.twiddled ? 1u << 3 : 0u) |
                      (info.vq ? 1u << 4 : 0u) | (info.mipmapped ? 1u << 5 : 0u) |
                      (info.stride ? 1u << 6 : 0u);
    std::vector<u8> header;
    header.insert(header.end(), {'D', 'C', 'T', 'X'});
    put32(header, kTextureHashVersion);
    put32(header, w);
    put32(header, h);
    put32(header, flags);

    if (info.vq) {
        // The whole 2 KB codebook, then one index byte per 2x2 block of the top level.
        const u32 codebook = info.address;
        const u32 indices = info.address + 256u * 8u + base_level_offset(info);
        const u32 index_bytes = (w / 2) * (h / 2);
        if (!in_range(codebook, 256u * 8u) || !in_range(indices, index_bytes))
            return out;
        out = std::move(header);
        out.insert(out.end(), vram + codebook, vram + codebook + 256u * 8u);
        out.insert(out.end(), vram + indices, vram + indices + index_bytes);
        return out;
    }

    u32 bytes = 0;
    switch (info.format) {
        case PixelFormat::Palette4: bytes = w * h / 2; break;
        case PixelFormat::Palette8: bytes = w * h; break;
        default: bytes = w * h * 2; break;
    }
    const u32 base = info.address + base_level_offset(info);
    if (!in_range(base, bytes))
        return out;
    out = std::move(header);
    out.insert(out.end(), vram + base, vram + base + bytes);

    if (info.indexed()) {
        if (!palette)
            return {};
        // The colours of the palette entries the texture actually uses, in index order. Unused
        // entries are left out on purpose: titles share a palette bank between textures, and a
        // change to someone else's colours must not rename this one.
        bool used[256]{};
        if (info.format == PixelFormat::Palette4) {
            for (u32 i = 0; i < bytes; ++i) {
                used[vram[base + i] & 0xFu] = true;
                used[vram[base + i] >> 4] = true;
            }
        } else {
            for (u32 i = 0; i < bytes; ++i) used[vram[base + i]] = true;
        }
        const u32 entries = info.format == PixelFormat::Palette4 ? 16u : 256u;
        for (u32 i = 0; i < entries; ++i) {
            if (!used[i])
                continue;
            const u32 index = info.palette_base + i;
            put32(out, index < 1024 ? palette[index] : 0u);
        }
    }
    return out;
}

bool texture_hash(const TextureInfo& info, const std::uint8_t* vram, std::size_t vram_size,
                  const std::uint32_t* palette, std::uint64_t& out) {
    const std::vector<u8> input = texture_hash_input(info, vram, vram_size, palette);
    if (input.empty())
        return false;
    out = xxh64(input.data(), input.size(), 0);
    return true;
}

std::string texture_format_name(const TextureInfo& info) {
    static const char* kFormats[8] = {"1555", "565",  "4444", "yuv422",
                                      "bump", "pal4", "pal8", "reserved"};
    std::string name = info.vq ? "vq" : "";
    name += kFormats[static_cast<unsigned>(info.format) & 7u];
    if (info.mipmapped)
        name += "mm";
    return name;
}

std::string texture_file_name(const TextureInfo& info, std::uint64_t hash) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "%ux%u_%s_%016llx.png", info.width, info.height,
                  texture_format_name(info).c_str(), static_cast<unsigned long long>(hash));
    return buf;
}

bool parse_texture_file_name(const std::string& name, std::uint64_t& hash) {
    if (name.size() < 4 + 16 + 1)
        return false;
    std::string ext = name.substr(name.size() - 4);
    for (char& c : ext) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (ext != ".png")
        return false;
    const std::size_t digits = name.size() - 4 - 16;
    if (name[digits - 1] != '_')
        return false;
    u64 v = 0;
    for (std::size_t i = digits; i < digits + 16; ++i) {
        const char c = name[i];
        u64 d;
        if (c >= '0' && c <= '9')
            d = static_cast<u64>(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = static_cast<u64>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            d = static_cast<u64>(c - 'A' + 10);
        else
            return false;
        v = (v << 4) | d;
    }
    hash = v;
    return true;
}

bool parse_flycast_file_name(const std::string& name, std::uint32_t& hash) {
    const std::size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0 || dot > 8)
        return false;
    std::string ext = name.substr(dot + 1);
    for (char& c : ext) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (ext != "png" && ext != "jpg" && ext != "jpeg")
        return false;
    u32 v = 0;
    for (std::size_t i = 0; i < dot; ++i) {
        const char c = name[i];
        u32 d;
        if (c >= '0' && c <= '9')
            d = static_cast<u32>(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = static_cast<u32>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            d = static_cast<u32>(c - 'A' + 10);
        else
            return false;
        v = (v << 4) | d;
    }
    hash = v;
    return true;
}

namespace {

// Calls `own(hash, path)` or `flycast(hash, path)` for every pack file under `dir`.
template <class Own, class Flycast>
std::error_code walk_pack(const std::filesystem::path& dir, Own own, Flycast flycast) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec),
         end;
         !ec && it != end; it.increment(ec)) {
        std::error_code file_ec;
        if (!it->is_regular_file(file_ec))
            continue;
        std::string name;
        for (const auto c : it->path().filename().native())  // names of another script never match
            name.push_back(c > 0 && c < 128 ? static_cast<char>(c) : '?');
        u64 hash;
        std::uint32_t short_hash;
        if (parse_texture_file_name(name, hash))
            own(hash, it->path());
        else if (parse_flycast_file_name(name, short_hash))
            flycast(short_hash, it->path());
    }
    return ec;
}

}  // namespace

TextureReplacer::~TextureReplacer() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
        jobs_.clear();
    }
    wake_.notify_all();
    for (auto& t : workers_) t.join();
}

bool TextureReplacer::open_pack(const std::filesystem::path& dir, std::string* error) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) {
        if (error)
            *error = "not a directory: " + dir.string();
        return false;
    }
    std::size_t duplicates = 0;
    const auto add = [&](auto& index, auto hash, const std::filesystem::path& path, bool flycast) {
        if (!index.emplace(hash, static_cast<int>(files_.size())).second) {
            ++duplicates;  // the first one found wins
            return;
        }
        File f;
        f.path = path;
        f.flycast = flycast;
        files_.push_back(std::move(f));
    };
    ec = walk_pack(
        dir, [&](u64 hash, const auto& path) { add(index_, hash, path, false); },
        [&](std::uint32_t hash, const auto& path) { add(flycast_, hash, path, true); });
    if (ec) {
        if (error)
            *error = "cannot read " + dir.string() + ": " + ec.message();
        return false;
    }
    if (duplicates)
        std::fprintf(stderr, "texture pack: %zu files repeat a hash already in the pack; ignored\n",
                     duplicates);
    return true;
}

std::size_t TextureReplacer::count_pack(const std::filesystem::path& dir) {
    std::size_t n = 0;
    std::error_code ec;
    if (std::filesystem::is_directory(dir, ec))
        walk_pack(dir, [&](u64, const auto&) { ++n; }, [&](std::uint32_t, const auto&) { ++n; });
    return n;
}

bool TextureReplacer::set_dump_dir(const std::filesystem::path& dir, std::string* error) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (!fs::is_directory(dir, ec)) {
        if (error)
            *error = "cannot create " + dir.string();
        return false;
    }
    dump_dir_ = dir;
    // What an earlier run already wrote is not written again.
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        u64 hash;
        if (parse_texture_file_name(it->path().filename().string(), hash))
            dumped_.insert(hash);
    }
    return true;
}

int TextureReplacer::locate(std::uint64_t hash) const {
    const auto it = index_.find(hash);
    return it == index_.end() ? -1 : it->second;
}

int TextureReplacer::locate(const FlycastHashes& hashes) const {
    for (const std::uint32_t h : {hashes.current, hashes.old_vq, hashes.oldest}) {
        if (h == 0)
            continue;
        if (const auto it = flycast_.find(h); it != flycast_.end())
            return it->second;
    }
    return -1;
}

TextureReplacer::Done TextureReplacer::decode(int file, const std::filesystem::path& path,
                                              bool flycast) {
    const auto t0 = std::chrono::steady_clock::now();
    Done d;
    d.file = file;
    d.ok = flycast ? read_image_file(path, true, d.image, &d.error)
                   : png::read_file(path, d.image, &d.error);
    d.ms = ms_since(t0);
    return d;
}

void TextureReplacer::settle(Done&& done) {
    File& f = files_[static_cast<std::size_t>(done.file)];
    load_ms += done.ms;
    if (!done.ok) {
        std::fprintf(stderr, "texture pack: %s: %s\n", f.path.string().c_str(), done.error.c_str());
        ++replace_failed;
        f.state = State::Failed;
        return;
    }
    f.image = std::move(done.image);
    f.state = State::Ready;
    f.used = ++clock_;
    retained_bytes_ += f.image.pixels.size() * 4;
    while (retained_bytes_ > retain_budget) {
        File* oldest = nullptr;
        for (File& o : files_)
            if (&o != &f && o.state == State::Ready && (!oldest || o.used < oldest->used))
                oldest = &o;
        if (!oldest)
            break;  // the one just loaded stays whatever its size: the caller is about to use it
        retained_bytes_ -= oldest->image.pixels.size() * 4;
        oldest->image = png::Image{};
        oldest->state = State::Idle;
    }
}

void TextureReplacer::work() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (true) {
        wake_.wait(lock, [&] { return stop_ || !jobs_.empty(); });
        if (stop_)
            return;
        const Job job = std::move(jobs_.front());
        jobs_.pop_front();
        lock.unlock();
        Done done = decode(job.file, job.path, job.flycast);
        lock.lock();
        done_.push_back(std::move(done));
    }
}

const png::Image* TextureReplacer::image(int file, const TextureInfo& info, bool& waiting) {
    waiting = false;
    if (file < 0 || static_cast<std::size_t>(file) >= files_.size())
        return nullptr;
    File& f = files_[static_cast<std::size_t>(file)];
    if (f.state == State::Idle && background) {
        f.state = State::Queued;
        if (workers_.empty()) {
            const unsigned n = std::clamp(std::thread::hardware_concurrency() / 2u, 1u, 6u);
            for (unsigned i = 0; i < n; ++i) workers_.emplace_back([this] { work(); });
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            jobs_.push_back({file, f.path, f.flycast});
        }
        wake_.notify_one();
    } else if (f.state == State::Idle) {
        settle(decode(file, f.path, f.flycast));
    }
    waiting = f.state == State::Queued;
    if (f.state != State::Ready)
        return nullptr;
    f.used = ++clock_;
    // A replacement may be any size, but a different shape stretches the art across the polygons.
    if (!f.shape_checked && static_cast<u64>(f.image.width) * info.height !=
                                static_cast<u64>(f.image.height) * info.width)
        std::fprintf(stderr,
                     "texture pack: %s is %ux%u, the original is %ux%u; it will be stretched\n",
                     f.path.filename().string().c_str(), f.image.width, f.image.height, info.width,
                     info.height);
    f.shape_checked = true;
    return &f.image;
}

const png::Image* TextureReplacer::find(const TextureInfo& info, std::uint64_t hash) {
    const bool was = std::exchange(background, false);
    bool waiting = false;
    const png::Image* found = image(locate(hash), info, waiting);
    background = was;
    return found;
}

bool TextureReplacer::collect(std::size_t max_bytes) {
    std::vector<Done> ready;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t bytes = 0;
        while (!done_.empty() && bytes < max_bytes) {
            bytes += done_.front().image.pixels.size() * 4;
            ready.push_back(std::move(done_.front()));
            done_.pop_front();
        }
    }
    for (Done& d : ready) settle(std::move(d));
    return !ready.empty();
}

bool TextureReplacer::settled(int file) const {
    return file < 0 || static_cast<std::size_t>(file) >= files_.size() ||
           files_[static_cast<std::size_t>(file)].state != State::Queued;
}

void TextureReplacer::dump(const TextureInfo& info, std::uint64_t hash,
                           const std::vector<std::uint32_t>& pixels) {
    if (dump_dir_.empty() || !dumped_.insert(hash).second)
        return;
    if (pixels.size() < static_cast<std::size_t>(info.width) * info.height)
        return;
    const auto t0 = std::chrono::steady_clock::now();
    const auto path = dump_dir_ / texture_file_name(info, hash);
    if (png::write_file(path, pixels.data(), info.width, info.height))
        ++dumped;
    else
        std::fprintf(stderr, "texture dump: cannot write %s\n", path.string().c_str());
    dump_ms += ms_since(t0);
}

}  // namespace dream::render
