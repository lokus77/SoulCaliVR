// Reads a JPEG or PNG file as RGBA (dreamcomp), for Flycast texture packs (texture_pack.h).
#pragma once

#include <filesystem>
#include <string>

#include "dream/render/png.h"

namespace dream::render {

// `bottom_up`: the file's first row is the picture's last, as Flycast writes and reads its packs;
// `out` always has row 0 at the top. Safe to call from several threads.
bool read_image_file(const std::filesystem::path& path, bool bottom_up, png::Image& out,
                     std::string* error = nullptr);

}  // namespace dream::render
