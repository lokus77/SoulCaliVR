// JPEG and PNG files for Flycast texture packs, through stb_image (third_party/stb, public
// domain). dreamcomp's own packs keep the decoder in png.cpp, whose rules their document states.
#include "dream/render/image_file.h"

#include <cstring>
#include <fstream>

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 16384
#include "stb_image.h"
#ifdef __clang__
#pragma clang diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace dream::render {

bool read_image_file(const std::filesystem::path& path, bool bottom_up, png::Image& out,
                     std::string* error) {
    const auto fail = [&](const char* why) {
        if (error)
            *error = why;
        return false;
    };
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
        return fail("cannot open the file");
    const std::streamoff size = in.tellg();
    if (size <= 0 || size > (std::streamoff{1} << 28))
        return fail("empty, or too large to be a texture");
    std::vector<stbi_uc> data(static_cast<std::size_t>(size));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(data.data()), size))
        return fail("cannot read the file");
    int w = 0, h = 0, n = 0;
    stbi_uc* px = stbi_load_from_memory(data.data(), static_cast<int>(size), &w, &h, &n, 4);
    if (!px)
        return fail(stbi_failure_reason() ? stbi_failure_reason() : "not a JPEG or PNG image");
    out.width = static_cast<std::uint32_t>(w);
    out.height = static_cast<std::uint32_t>(h);
    out.pixels.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    const std::size_t row = static_cast<std::size_t>(w) * 4;
    for (int y = 0; y < h; ++y)
        std::memcpy(reinterpret_cast<stbi_uc*>(out.pixels.data()) + static_cast<std::size_t>(y) * row,
                    px + static_cast<std::size_t>(bottom_up ? h - 1 - y : y) * row, row);
    stbi_image_free(px);
    return true;
}

}  // namespace dream::render
