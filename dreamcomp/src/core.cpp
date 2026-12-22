// The dreamcomp core launcher extension: settings, bare-launch defaults, widescreen and
// presentation. Linked into every port executable (cmake/DreamcompPort.cmake).
//
// Flags it adds (`--help` lists them under "dreamcomp"):
//   --widescreen / --no-widescreen   override the saved setting for this run
//   --fit letterbox|crop|stretch     how the picture fills the window
//   --set KEY=VALUE                  override any setting for this run
//   --save-settings                  write this run's overrides back to the settings file
//   --settings FILE                  use FILE instead of the per-user settings file
//   --launcher / --no-launcher       open (or skip) the launcher window (docs/FRONTEND.md)
//   --launcher-screenshot FILE.png   render the frontend's screens to PNGs and exit
//   --launcher-screen NAME           the screen to open / to capture (--launcher-tab: alias)
// In a window, Escape or a pad's Select/Back opens the settings panel over the running game.
//   --launcher-size WxH              the launcher window's size (default 1280x720)
// Settings it turns into engine flags: texture_pack, dump_textures (docs/TEXTURE-PACKS.md),
// rumble (--rumble), mods (--mod, docs/MODS.md), aspect, fullscreen, scale.
#include <atomic>
#include <mutex>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "dream/render/display_list.h"
#include "dream/render/vr_pad.h"
#include "dream/runtime/host_ext.h"
#include "dream/runtime/system.h"
#include "dreamcomp/port.h"
#include "dreamcomp/hud.h"
#include "dreamcomp/sharp2d.h"
#include "dreamcomp/settings.h"

#include "dreamcomp/frontend.h"

#ifndef DREAMCOMP_VERSION
#define DREAMCOMP_VERSION "?"
#endif

#if __has_include("dream/render/vk/present.h") && defined(DREAM_WITH_RENDERER)
#include "dream/render/vk/present.h"
#define DREAMCOMP_HAS_PRESENTER 1
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace dreamcomp {

namespace {

const PortInfo* g_port = nullptr;
Settings g_settings;
// Function-local: the port's generated initialiser may run before this file's globals.
std::string& port_version_ref() {
    static std::string v;
    return v;
}

// "dreamcomp 0.1.0 · Soulcalibur 0.1.0", bottom-left in the launcher.
std::string version_line() {
    std::string v = std::string("dreamcomp ") + DREAMCOMP_VERSION;
    if (g_port && g_port->title)
        v += std::string("  \xC2\xB7  ") + g_port->title +
             (port_version_ref().empty() ? std::string() : " " + port_version_ref());
    return v;
}

// What the launcher and the menu show instead when the port is signed: "SoulCaliVR 0.3.3 By LoKuS".
// The log keeps version_line(), which also names the dreamcomp it was built with.
std::string signature() {
    if (!g_port || !g_port->title || !g_port->author)
        return version_line();
    return std::string(g_port->title) +
           (port_version_ref().empty() ? std::string() : " " + port_version_ref()) + " By " +
           g_port->author;
}

// The log (docs/FRONTEND.md, "The log"). A double-clicked game has a console window of its own,
// or none, and what it prints is lost when it closes: then everything goes to `log.txt` beside
// the settings instead, the previous run's kept as `log-prev.txt`. Started from a terminal, or
// with its output already sent somewhere, nothing changes. The setting `log = false` turns it
// off; DREAMCOMP_LOG=1 forces it, for tests.
void open_log(const std::filesystem::path& config_dir, bool double_clicked) {
    const char* env = std::getenv("DREAMCOMP_LOG");
    const bool forced = env && *env && *env != '0';
    if (!forced && (!double_clicked || !g_settings.get_bool("log", true)))
        return;
#ifdef _WIN32
    if (!forced) {
        const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        const DWORD kind = out && out != INVALID_HANDLE_VALUE ? GetFileType(out) : FILE_TYPE_UNKNOWN;
        if (kind == FILE_TYPE_DISK || kind == FILE_TYPE_PIPE)
            return;
        DWORD ids[2];
        if (GetConsoleProcessList(ids, 2) > 1)
            return;  // someone else's terminal
    }
#else
    if (!forced)
        return;
#endif
    std::error_code ec;
    std::filesystem::create_directories(config_dir, ec);
    const auto file = config_dir / "log.txt", previous = config_dir / "log-prev.txt";
    std::filesystem::remove(previous, ec);
    std::filesystem::rename(file, previous, ec);
    {
        std::FILE* probe = std::fopen(file.string().c_str(), "w");
        if (!probe)
            return;  // a folder that cannot be written: keep the console
        std::fclose(probe);
    }
    std::printf("log: %s\n", file.string().c_str());
    std::fflush(stdout);
    // Appending, both streams share the file without writing over each other; unbuffered, a crash
    // loses nothing.
    if (!std::freopen(file.string().c_str(), "a", stdout) ||
        !std::freopen(file.string().c_str(), "a", stderr))
        return;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    std::string line = version_line();
    for (std::size_t at; (at = line.find("\xC2\xB7")) != std::string::npos;) line.replace(at, 2, "-");
    const std::time_t now = std::time(nullptr);
    char when[32] = "";
    if (const std::tm* tm = std::localtime(&now))
        std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", tm);
    std::printf("%s\nstarted %s\n", line.c_str(), when);
}

std::filesystem::path exe_dir(const std::string& argv0) {
#ifdef _WIN32
    wchar_t buf[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH)
        return std::filesystem::path(buf).parent_path();
#endif
    std::error_code ec;
    auto p = std::filesystem::absolute(argv0, ec);
    return ec ? std::filesystem::current_path() : p.parent_path();
}

bool has_flag(const std::vector<std::string>& a, const char* f) {
    return std::find(a.begin(), a.end(), f) != a.end();
}

std::string flag_value(const std::vector<std::string>& a, const char* f) {
    for (std::size_t i = 1; i + 1 < a.size(); ++i)
        if (a[i] == f)
            return a[i + 1];
    return {};
}

// Removes every `f` (and its value when `takes_value`) so the engine never sees the flag.
void drop_flag(std::vector<std::string>& a, const char* f, bool takes_value) {
    for (std::size_t i = 1; i < a.size();) {
        if (a[i] == f)
            a.erase(a.begin() + static_cast<std::ptrdiff_t>(i),
                    a.begin() + static_cast<std::ptrdiff_t>(std::min(a.size(), i + (takes_value ? 2 : 1))));
        else
            ++i;
    }
}

// `rumble` (0-100, default 100) -> --rumble N; `volume` (0-100) -> --volume N; `mods = a,b` -> --mod <config dir>/mods/a ...
// (first wins, docs/MODS.md). A flag the user passed wins over the setting.
void add_input_and_mod_flags(std::vector<std::string>& args,
                             const std::filesystem::path& config_dir) {
    if (!has_flag(args, "--rumble") && !g_settings.get("rumble").empty()) {
        args.push_back("--rumble");
        args.push_back(std::to_string(std::clamp(g_settings.get_int("rumble", 100), 0, 100)));
    }
    if (!has_flag(args, "--volume") && !g_settings.get("volume").empty()) {
        args.push_back("--volume");
        args.push_back(std::to_string(std::clamp(g_settings.get_int("volume", 100), 0, 100)));
    }
    if (!has_flag(args, "--soft-clip") && g_settings.get("clip", "hard") == "soft")
        args.push_back("--soft-clip");
    if (has_flag(args, "--mod"))
        return;
    const std::string mods = g_settings.get("mods");
    std::size_t at = 0;
    while (at < mods.size()) {
        std::size_t comma = mods.find(',', at);
        if (comma == std::string::npos)
            comma = mods.size();
        std::string name = mods.substr(at, comma - at);
        at = comma + 1;
        const auto b = name.find_first_not_of(" \t");
        if (b == std::string::npos)
            continue;
        name = name.substr(b, name.find_last_not_of(" \t") - b + 1);
        const auto dir = config_dir / "mods" / name;
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) {
            std::fprintf(stderr, "dreamcomp: mod %s: no folder %s\n", name.c_str(),
                         dir.string().c_str());
            continue;
        }
        args.push_back("--mod");
        args.push_back(dir.string());
    }
}

// Texture packs and dumps (docs/TEXTURE-PACKS.md). `texture_pack` names the pack directory;
// unset, `<config dir>/textures` is used when it exists, and "off" turns packs off.
// `dump_textures = true` writes every new texture to `<config dir>/texture_dump/`. The config dir
// is the settings file's own directory, so `--settings` moves both with it. A flag the user passed
// wins over the setting.
void add_texture_flags(std::vector<std::string>& args, const std::filesystem::path& config_dir) {
    if (!has_flag(args, "--texture-pack")) {
        std::string pack = g_settings.get("texture_pack");
        std::error_code ec;
        if (pack.empty() && std::filesystem::is_directory(config_dir / "textures", ec))
            pack = (config_dir / "textures").string();
        if (pack == "off" || pack == "none" || pack == "false")
            pack.clear();
        if (!pack.empty()) {
            args.push_back("--texture-pack");
            args.push_back(pack);
        }
    }
    if (!has_flag(args, "--dump-textures") && g_settings.get_bool("dump_textures", false)) {
        args.push_back("--dump-textures");
        args.push_back((config_dir / "texture_dump").string());
    }
}

// "16:9" -> 1.7778. The setting `aspect` (default 16:9) applies to ports that implement
// PortInfo::widescreen; others stay 4:3. The older `widescreen = false` key still means 4:3.
float parse_aspect(const std::string& s) {
    const auto colon = s.find(':');
    if (colon == std::string::npos)
        return 4.0f / 3.0f;
    const float w = std::strtof(s.c_str(), nullptr);
    const float h = std::strtof(s.c_str() + colon + 1, nullptr);
    return (w > 0.0f && h > 0.0f) ? std::clamp(w / h, 4.0f / 3.0f, 4.0f) : 4.0f / 3.0f;
}

// Aspect ratio, as in the N64 recomps: `aspect = original` always shows the 4:3 picture (bars
// on a wider window), `expanded` widens the game's view to the window's own shape, never
// stretching. Older values ("4:3", "16:9", ...) read as original / expanded.
bool expanded_aspect() {
    if (!g_port || !g_port->widescreen)
        return false;
    const std::string a = g_settings.get("aspect", "expanded");
    if (a == "original" || a == "4:3")
        return false;
    if (g_settings.get("aspect").empty() && !g_settings.get("widescreen").empty())
        return g_settings.get_bool("widescreen", true);
    return true;
}

// The shape in effect now: 4:3, or with Expanded the window's (clamped to what the port has been
// verified with); kept by Core::follow_window(), read by the widescreen hook and the HUD fix.
float g_aspect_now = 4.0f / 3.0f;

float target_aspect() { return g_aspect_now; }

// `--aspect W:H` wider than 4:3 on the command line: that fixed shape for this run, whatever the
// window's (headless shots and tests at 21:9 without a 21:9 screen). 0: follow the window. Not a
// setting: the saved `aspect` keeps meaning original / expanded.
float g_fixed_aspect = 0.0f;

float parse_ratio(const std::string& s) {
    float w = 0.0f, h = 0.0f;
    if (std::sscanf(s.c_str(), "%f:%f", &w, &h) == 2 && w > 0.0f && h > 0.0f)
        return w / h;
    return 0.0f;
}

// The shape Expanded asks for from a window of `window_aspect` (0: not known yet).
float expanded_target(float window_aspect) {
    const float a = g_fixed_aspect > 0.0f ? g_fixed_aspect
                    : window_aspect > 0.0f ? window_aspect
                                           : 16.0f / 9.0f;
    return std::clamp(a, 4.0f / 3.0f, g_port ? g_port->max_aspect : 4.0f / 3.0f);
}

class Core final : public dream::host::Extension {
public:
    const char* name() const override { return "dreamcomp"; }

    void adjust_args(std::vector<std::string>& args) override {
        const bool bare = args.size() == 1;
        const std::string id = g_port && g_port->id ? g_port->id : "dreamcomp";
        // Launcher flags are dreamcomp's alone: take them out before the engine parses.
        const bool want_launcher = has_flag(args, "--launcher");
        const char* env_nl = std::getenv("DREAMCOMP_NO_LAUNCHER");
        const bool no_launcher =
            has_flag(args, "--no-launcher") || (env_nl && *env_nl && *env_nl != '0');
        const std::string shot = flag_value(args, "--launcher-screenshot");
        std::string shot_tab = flag_value(args, "--launcher-screen");
        if (shot_tab.empty())
            shot_tab = flag_value(args, "--launcher-tab");
        const std::string shot_size = flag_value(args, "--launcher-size");
        drop_flag(args, "--launcher", false);
        drop_flag(args, "--no-launcher", false);
        drop_flag(args, "--launcher-screenshot", true);
        drop_flag(args, "--launcher-tab", true);
        drop_flag(args, "--launcher-screen", true);
        drop_flag(args, "--launcher-size", true);
        // Double-clicked, or the launcher asked for: the play path with the saved settings.
        const bool play = bare || want_launcher;

        std::filesystem::path file = flag_value(args, "--settings");
        if (file.empty())
            if (const char* env = std::getenv("DREAMCOMP_SETTINGS"))
                file = env;
        if (file.empty())
            file = default_config_dir(id) / "settings.ini";
        g_settings.load(file);
        open_log(file.parent_path(), bare);
        // Controls live beside the settings (the launcher reads and writes the same file).
        if (!has_flag(args, "--bindings")) {
            args.push_back("--bindings");
            args.push_back((file.parent_path() / "bindings.txt").string());
        }

        if (!has_flag(args, "--config")) {
            // A packaged port keeps its config next to the executable; a build tree one level up.
            const auto dir = exe_dir(args[0]);
            for (const auto& cand : {dir / (id + ".toml"), dir / "game" / (id + ".toml"),
                                     dir.parent_path().parent_path() / "game" / (id + ".toml")}) {
                if (std::filesystem::exists(cand)) {
                    args.push_back("--config");
                    args.push_back(cand.string());
                    break;
                }
            }
        }
        // The launcher runs before anything is derived from the settings: Start saves the
        // player's choices, and everything below builds the engine's flags from them.
        if (!shot.empty() || (play && !no_launcher))
            run_launcher(args, shot, shot_tab, shot_size);
        // `--set` is parsed after this, but the texture keys decide which engine flags to add
        // here, so those two are applied now. parse_arg sets them again to the same value, and a
        // setting only becomes dirty once, so --save-settings behaves as it does for any key.
        for (std::size_t i = 1; i + 1 < args.size(); ++i) {
            if (args[i] != "--set")
                continue;
            const std::string& kv = args[i + 1];
            const auto eq = kv.find('=');
            const std::string key = kv.substr(0, eq);
            if (eq != std::string::npos &&
                (key == "texture_pack" || key == "dump_textures" || key == "aspect" ||
                 key == "fullscreen" || key == "vr" || key == "vr_depth" || key == "vr_size" || key == "vr_distance" || key == "vr_camera" || key == "vr_rate" || key == "vr_pad" || key == "scale" || key == "rumble" || key == "mods" || key == "volume" || key == "clip" ||
                 key == "fps" || key == "frame_timing" || key == "latency"))
                g_settings.set(key, kv.substr(eq + 1));
        }
        // The aspect flags decide the render target's shape, which the engine needs before it
        // parses anything: apply them now too (parse_arg consumes them later).
        for (std::size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "--widescreen")
                g_settings.set("aspect", "16:9");
            else if (args[i] == "--no-widescreen")
                g_settings.set("aspect", "4:3");
            else if (args[i] == "--aspect" && i + 1 < args.size()) {
                g_settings.set("aspect", args[i + 1]);
                const float r = parse_ratio(args[i + 1]);
                g_fixed_aspect = r > 4.0f / 3.0f + 0.01f ? r : 0.0f;
            }
        }
        add_texture_flags(args, g_settings.file().parent_path());
        add_input_and_mod_flags(args, g_settings.file().parent_path());
        // Expanded starts at 16:9 (the window opens at that shape) and then follows the window.
        g_aspect_now = expanded_aspect() ? expanded_target(0.0f) : 4.0f / 3.0f;
        const float aspect = target_aspect();
        if (aspect > 4.0f / 3.0f + 0.01f && g_port->widescreen_anamorphic &&
            !has_flag(args, "--render-aspect")) {
            args.push_back("--render-aspect");
            args.push_back(std::to_string(aspect));
        }
        if (g_settings.get_bool("fullscreen", false) && !has_flag(args, "--fullscreen"))
            args.push_back("--fullscreen");
        // PCVR (engine vk/xr.h): the picture also on a virtual screen in an OpenXR headset.
        // vr: false, true (stereoscopic 3D), flat or immersive; vr_depth: percent; vr_size,
        // vr_distance: metres; vr_camera (immersive): follow (default) or steps;
        // vr_rate: headset (default: a picture per refresh of the headset) or game (60).
        const bool vr_flat = g_settings.get("vr") == "flat";
        const bool vr_immersive = g_settings.get("vr") == "immersive";
        if (vr_on_setting() && !has_flag(args, "--vr") && !has_flag(args, "--vr-preview"))
            args.push_back("--vr");
        if (vr_immersive && !has_flag(args, "--vr-immersive"))
            args.push_back("--vr-immersive");
        if (g_settings.get("vr_camera") != "steps" && !has_flag(args, "--vr-follow"))
            args.push_back("--vr-follow");
        if (g_settings.get("vr_rate") == "game" && !has_flag(args, "--vr-game-rate"))
            args.push_back("--vr-game-rate");
        if (vr_flat && !has_flag(args, "--vr-flat"))
            args.push_back("--vr-flat");
        for (const auto& [key, flag] : {std::pair{"vr_depth", "--vr-depth"},
                                        std::pair{"vr_size", "--vr-size"},
                                        std::pair{"vr_distance", "--vr-distance"}})
            if (!g_settings.get(key).empty() && !has_flag(args, flag)) {
                args.push_back(flag);
                args.push_back(g_settings.get(key));
            }
        // Frame rate (docs/INTERPOLATION.md): auto blends a frame between game frames on displays
        // above 60 Hz; 120 forces it; 60 is the game's own rate only.
        if (!has_flag(args, "--interpolate") && !has_flag(args, "--interpolate-auto")) {
            const std::string fps = g_settings.get("fps", "auto");
            if (fps == "auto")
                args.push_back("--interpolate-auto");
            else if (fps == "120")
                args.push_back("--interpolate");
        }
        // Frame timing (docs/PACING.md): "display" (default) paces the game at the display's
        // rate when it is within 0.5 % of the game's, so a 60 Hz panel never repeats a frame;
        // "exact" keeps the Dreamcast's 59.94 Hz.
        if (g_settings.get("frame_timing", "display") != "exact" && !has_flag(args, "--sync-display"))
            args.push_back("--sync-display");
        // Latency (docs/PACING.md): "low" presents through DXGI on Windows (about 13 ms less where
        // every frame is finished in time); "standard" (default) through the Vulkan swapchain.
        if (g_settings.get("latency", "standard") == "low" && !has_flag(args, "--present-path")) {
            args.push_back("--present-path");
            args.push_back("dxgi");
        }

        // For the in-game menu (wants_overlay()).
        config_path_ = flag_value(args, "--config");
        exe_dir_ = exe_dir(args[0]);
        // HUD overrides: the port's beside its config, the player's beside the settings.
        if (!config_path_.empty())
            hud_port_file_ = config_path_.parent_path() / "hud_overrides.ini";
        if (!g_settings.file().empty())
            hud_user_file_ = g_settings.file().parent_path() / "hud_overrides.ini";
        load_hud_overrides();

        if (!has_flag(args, "--disc")) {
            const std::string disc = g_settings.get("disc");
            if (!disc.empty()) {
                args.push_back("--disc");
                args.push_back(disc);
            }
        }
        // Played in a window -- double-clicked, --launcher, or `--window` (tools/dc.py run) -- with
        // the player's saved choices. A flag given on the command line wins (scenarios pass their
        // own --scale and --vmu). Until 2026-10-07 only the first two got them: `dc.py run
        // --window` started at 1x and with no memory card, so the game could not save.
        if (play || has_flag(args, "--window")) {
            if (!has_flag(args, "--window"))
                args.push_back("--window");
            if (!has_flag(args, "--scale")) {
                args.push_back("--scale");
                args.push_back(std::to_string(std::clamp(g_settings.get_int("scale", 2), 1, 8)));
            }
            if (!has_flag(args, "--vmu")) {
                const std::string vmu = g_settings.get(
                    "vmu", (default_config_dir(id) / "vmu_a1.bin").string());
                // The engine creates a missing card, but not the folder it lives in, which on a
                // first launch does not exist yet.
                std::error_code ec;
                std::filesystem::create_directories(std::filesystem::path(vmu).parent_path(), ec);
                args.push_back("--vmu");
                args.push_back(vmu);
            }
        }
    }

    int parse_arg(int i, int argc, char** argv) override {
        const char* a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[i + 1] : nullptr; };
        if (!std::strcmp(a, "--widescreen") || !std::strcmp(a, "--no-widescreen"))
            return 1;  // applied in adjust_args
        if (!std::strcmp(a, "--aspect") && next())
            return 2;  // applied in adjust_args
        if (!std::strcmp(a, "--fit") && next()) {
            g_settings.set("fit", next());
            return 2;
        }
        if (!std::strcmp(a, "--settings") && next())
            return 2;  // consumed in adjust_args
        if (!std::strcmp(a, "--save-settings")) {
            save_on_exit_ = true;
            return 1;
        }
        if (!std::strcmp(a, "--set") && next()) {
            const std::string kv = next();
            const auto eq = kv.find('=');
            if (eq != std::string::npos)
                g_settings.set(kv.substr(0, eq), kv.substr(eq + 1));
            return 2;
        }
        return 0;
    }

    // The launcher window (docs/FRONTEND.md). Quit ends the process; Start returns with the
    // settings saved; a launcher that cannot open says why and the game starts as before.
    static void run_launcher(const std::vector<std::string>& args, const std::string& shot,
                             const std::string& tab, const std::string& size) {
#ifdef DREAMCOMP_WITH_FRONTEND
        frontend::LaunchContext ctx;
        ctx.settings = &g_settings;
        ctx.port = g_port;
        ctx.config = flag_value(args, "--config");
        ctx.exe_dir = exe_dir(args[0]);
        ctx.screenshot = shot;
        ctx.tab = tab;
        ctx.version = signature();
        if (const auto x = size.find('x'); x != std::string::npos) {
            ctx.width = std::clamp(std::atoi(size.c_str()), 640, 7680);
            ctx.height = std::clamp(std::atoi(size.c_str() + x + 1), 360, 4320);
        }
        std::string err;
        const auto out = frontend::run_launcher(ctx, &err);
        if (!shot.empty()) {
            if (out == frontend::Outcome::Error)
                std::fprintf(stderr, "launcher: %s\n", err.c_str());
            std::fflush(stdout);
            std::exit(out == frontend::Outcome::Error ? 1 : 0);
        }
        if (out == frontend::Outcome::Quit) {
            std::fflush(stdout);
            std::exit(0);
        }
        if (out == frontend::Outcome::Error)
            std::fprintf(stderr, "launcher: %s; starting the game directly\n", err.c_str());
#else
        (void)args, (void)tab, (void)size;
        if (!shot.empty()) {
            std::fprintf(stderr, "launcher: this build has no launcher (SDL3 not found)\n");
            std::exit(1);
        }
#endif
    }

    void usage(std::FILE* out) override {
        std::fprintf(out,
                     "\ndreamcomp:\n"
                     "  --aspect W:H           4:3 (original), 16:9, 21:9 or 32:9: a wider view, not\n"
                     "                         a stretch (ports with widescreen support), fixed for\n"
                     "                         this run (clamped to the port's maximum); `expanded`\n"
                     "                         follows the window\n"
                     "  --widescreen / --no-widescreen  shorthand for --aspect 16:9 / 4:3\n"
                     "  --fit MODE             letterbox, crop or stretch (default crop: no bars)\n"
                     "  --set KEY=VALUE        override one setting for this run\n"
                     "  --save-settings        keep this run's overrides\n"
                     "  --settings FILE        settings file (default: %s)\n"
                     "  --launcher             open the launcher window first (the default\n"
                     "                         when started with no arguments)\n"
                     "  --no-launcher          skip it (also DREAMCOMP_NO_LAUNCHER=1)\n"
                     "  --launcher-screenshot FILE.png  write the frontend's screens as PNGs, exit\n"
                     "  --launcher-screen NAME launcher, or settings/TAB (general, controls,\n"
                     "                         graphics, sound, mods)\n"
                     "  In a window, Escape or a pad's Select/Back opens the settings panel over\n"
                     "  the running game; DREAMCOMP_NO_OVERLAY=1 turns that off.\n"
                     "  --launcher-size WxH    launcher window size (default 1280x720)\n"
                     "  Settings rumble=0..100, volume=0..100 and mods=a,b add --rumble,\n"
                     "  --volume and --mod\n"
                     "  <settings dir>/mods/<name> (first wins).\n"
                     "  Settings texture_pack=DIR|off and dump_textures=true add --texture-pack\n"
                     "  and --dump-textures (default pack: <settings dir>/textures if present).\n"
                     "  Started with no arguments, the launcher opens; Start Game plays in a\n"
                     "  window with the saved settings (disc, scale, memory card).\n",
                     g_settings.file().string().c_str());
    }

    void on_start(dream::System& sys) override {
        // Settings changed by flags this run are not saved unless asked: a test run must not
        // leave its choices behind in the player's file.
        launch_dirty_ = g_settings.dirty();
        // Always on: a widened picture never stretches the HUD (Daniel's rule).
        // DREAMCOMP_NO_HUD_FIX=1 shows the stretched HUD, for comparison.
        hud_fix_ = std::getenv("DREAMCOMP_NO_HUD_FIX") == nullptr;
        hud_edges_ = g_settings.get("hud_layout", "edges") != "center";
        // `sharp_2d` (default true): 1:1 2D quads point sampled, as the console showed them at 1x
        // (include/dreamcomp/sharp2d.h). DREAMCOMP_NO_SHARP_2D=1 forces it off, for comparison.
        sharp_2d_ = g_settings.get_bool("sharp_2d", true) &&
                    std::getenv("DREAMCOMP_NO_SHARP_2D") == nullptr;
        apply_presentation();
        if (g_port && g_port->on_start)
            g_port->on_start(sys, g_settings);
        std::printf("dreamcomp: %s, settings %s%s\n", g_port && g_port->title ? g_port->title : "?",
                    g_settings.file().string().c_str(),
                    expanded_aspect() ? ", aspect expanded" : ", aspect original");
    }

    // Expanded: the view follows the window's shape. A new shape is taken once the window has
    // kept it for a quarter of a second, so dragging an edge does not rebuild the render target
    // every frame. Original: back to 4:3.
    void follow_window() {
        if (!g_port || !g_port->widescreen)
            return;
        auto& hc = dream::host::host_controls();
        const float want = expanded_aspect()
                               ? expanded_target(hc.window_aspect ? hc.window_aspect() : 0.0f)
                               : 4.0f / 3.0f;
        if (std::fabs(want - g_aspect_now) < 0.005f) {
            settle_ = 0;
            return;
        }
        if (std::fabs(want - settle_aspect_) > 0.002f) {
            settle_aspect_ = want;
            settle_ = 0;
            return;
        }
        if (++settle_ < 15)
            return;
        settle_ = 0;
        g_aspect_now = want;
        if (g_port->widescreen_anamorphic && hc.set_render_aspect)
            hc.set_render_aspect(want);
    }

    void on_vblank(dream::System& sys) override {
#ifdef DREAMCOMP_WITH_FRONTEND
        if (overlay_)
            overlay_->on_vblank(vblanks_);
#endif
        ++vblanks_;
        follow_window();
        if (vblanks_ % 60 == 0)
            keep_vr_view(false);
        if (g_port && g_port->widescreen)
            g_port->widescreen(sys, widescreen() ? target_aspect() : 4.0f / 3.0f);
        if (g_port && g_port->on_vblank)
            g_port->on_vblank(sys, g_settings);
    }

    bool has_world_camera() override { return g_port && g_port->camera && g_port->open_view; }
    bool world_camera(dream::System& sys, dream::render::WorldCamera& out) override {
        return has_world_camera() && g_port->camera(sys, out);
    }
    void vr_pad(dream::render::VrPadLayout& layout) override {
        if (g_port && g_port->vr_pad)
            g_port->vr_pad(layout);
        layout.read(g_settings.get("vr_pad"));  // the player's own, from the Controls tab
    }
    void open_view(dream::System& sys, bool on) override {
        if (has_world_camera())
            g_port->open_view(sys, on);
    }

    // Widescreen HUD correction (PortInfo::hud, docs/HUD.md, src/hud.cpp) with the port's and the
    // player's overrides. While the F1 editor watches, every frame also leaves a snapshot of the
    // HUD for it -- with a 4:3 picture too, where nothing is moved.
    void on_frame(dream::render::Frame& frame) override {
        // Before the HUD correction, which moves pieces off whole console pixels.
        if (sharp_2d_)
            sharpened_ += sharpen_2d(frame);
        if (!g_port || !g_port->hud.enabled)
            return;
        const bool watching = hud_watch_.load(std::memory_order_relaxed);
        const bool apply = widescreen() && hud_fix_;
        if (!apply && !watching)
            return;
        hud::Snapshot snap;
        hud::Stats stats;
        hud::correct(frame, g_port->hud, apply ? target_aspect() : 4.0f / 3.0f, hud_edges_, apply,
                     hud_overrides_, watching ? &snap : nullptr, stats);
        hud_corrected_ += stats.corrected;
        if (!watching)
            return;
        snap.image_aspect = widescreen() ? target_aspect() : 4.0f / 3.0f;
        snap.frame = ++hud_snap_seq_;  // not vblanks_: a paused game redraws without a vblank
        snap.port_overrides = hud_port_overrides_.items.size();
        snap.user_overrides = hud_user_overrides_.items.size();
        snap.unsaved = hud_unsaved_;
        snap.status = hud_status_;
        snap.user_file = hud_user_file_.string();
        std::lock_guard<std::mutex> lock(hud_mutex_);
        hud_snapshot_ = std::move(snap);
        hud_snapshot_ready_ = true;
    }

    // --- HUD overrides (game thread) ---
    void load_hud_overrides() {
        hud_port_overrides_.items.clear();
        hud_user_overrides_.items.clear();
        std::string err;
        if (!hud_port_file_.empty() && !hud_port_overrides_.load(hud_port_file_, &err))
            std::fprintf(stderr, "dreamcomp: %s\n", err.c_str());
        err.clear();
        if (!hud_user_file_.empty() && !hud_user_overrides_.load(hud_user_file_, &err))
            std::fprintf(stderr, "dreamcomp: %s\n", err.c_str());
        rebuild_hud_overrides();
        if (!hud_overrides_.items.empty())
            std::printf("dreamcomp: HUD overrides: %zu from the port, %zu from the player\n",
                        hud_port_overrides_.items.size(), hud_user_overrides_.items.size());
    }
    void rebuild_hud_overrides() {
        hud_overrides_.items = hud_port_overrides_.items;
        hud_overrides_.items.insert(hud_overrides_.items.end(), hud_user_overrides_.items.begin(),
                                    hud_user_overrides_.items.end());
    }
    // The player's override for `box`: the one that decided it if that is the player's, else a
    // new one covering the element (2 px of slack) and its textures.
    // An element wider than the rule's full_width spans the screen: a grouping accident (pieces
    // chained across it), and a new override from it would catch everything with its textures
    // everywhere. Large but narrower elements are real (Jet Grind Radio: a 486x484 picture Daniel
    // could not edit when the guard also refused anything over half the screen's area).
    static bool too_large(const hud::Box& box) {
        const float full = g_port ? g_port->hud.full_width : 600.0f;
        return box.ox1 - box.ox0 > full;
    }
    hud::Override& user_override_for(const hud::Box& box) {
        const int port_n = static_cast<int>(hud_port_overrides_.items.size());
        if (box.override_index >= port_n &&
            box.override_index - port_n < static_cast<int>(hud_user_overrides_.items.size()))
            return hud_user_overrides_.items[static_cast<std::size_t>(box.override_index - port_n)];
        hud::Override o;
        o.x0 = std::floor(box.ox0) - 2.0f;
        o.y0 = std::floor(box.oy0) - 2.0f;
        o.x1 = std::ceil(box.ox1) + 2.0f;
        o.y1 = std::ceil(box.oy1) + 2.0f;
        o.tcws = box.tcws;
        hud_user_overrides_.items.push_back(std::move(o));
        return hud_user_overrides_.items.back();
    }
    void hud_edit(const hud::Box& box, hud::Edit edit) {
        using hud::Anchor;
        const int port_n = static_cast<int>(hud_port_overrides_.items.size());
        const bool own = box.override_index >= port_n;  // edits the player's own override
        if (edit != hud::Edit::Reset && !own && too_large(box)) {
            hud_status_ = "this outline spans most of the screen: it is several elements the "
                          "grouping chained together. Right click resets an override that made it; "
                          "edit the pieces once they show separately.";
            std::printf("hud editor: refused an override over %.0f,%.0f-%.0f,%.0f (too large)\n",
                        box.ox0, box.oy0, box.ox1, box.oy1);
            return;
        }
        switch (edit) {
            case hud::Edit::Cycle: {
                const Anchor next = box.anchor == Anchor::Left     ? Anchor::Center
                                    : box.anchor == Anchor::Center ? Anchor::Right
                                    : box.anchor == Anchor::Right  ? Anchor::Stretch
                                                                   : Anchor::Left;
                user_override_for(box).anchor = next;
                hud_status_ = std::string("element set to ") + hud::name(next);
                break;
            }
            case hud::Edit::Add:
                user_override_for(box).anchor = Anchor::Auto;
                hud_status_ = "piece added to the HUD (automatic anchor)";
                break;
            case hud::Edit::Reset:
                if (box.override_index >= port_n) {
                    hud_user_overrides_.items.erase(hud_user_overrides_.items.begin() +
                                                    (box.override_index - port_n));
                    hud_status_ = "override removed";
                } else if (box.override_index >= 0) {
                    user_override_for(hud::Box{box}).anchor = Anchor::Auto;  // masks the port's
                    hud_status_ = "port override masked: automatic anchor";
                } else {
                    hud_status_ = "nothing to reset: this element is automatic";
                    return;
                }
                break;
        }
        hud_unsaved_ = true;
        rebuild_hud_overrides();
    }
    // The F2 list: an anchor chosen from a dropdown rather than cycled by clicks.
    void hud_set(const hud::Box& box, const std::string& value) {
        using hud::Anchor;
        const int port_n = static_cast<int>(hud_port_overrides_.items.size());
        if (value == "none")
            return;  // a grey piece left out of the HUD: nothing to record
        if (value == "auto" && box.hud) {
            if (box.override_index < 0) {
                hud_status_ = "already automatic";
                return;
            }
            hud_edit(box, hud::Edit::Reset);
            return;
        }
        Anchor a = Anchor::Auto;
        if (value != "auto" && !hud::parse(value, a))
            return;
        if (box.override_index < port_n && too_large(box)) {
            hud_status_ = "this outline spans the screen: it is several elements chained together";
            std::printf("hud editor: refused an override over %.0f,%.0f-%.0f,%.0f (too large)\n",
                        box.ox0, box.oy0, box.ox1, box.oy1);
            return;
        }
        user_override_for(box).anchor = a;
        hud_status_ = std::string(box.hud ? "element set to " : "piece added: ") + hud::name(a);
        std::printf("hud editor: set %s at %.0f,%.0f-%.0f,%.0f\n", hud::name(a), box.ox0, box.oy0,
                    box.ox1, box.oy1);
        hud_unsaved_ = true;
        rebuild_hud_overrides();
    }

    void hud_save() {
        std::string err;
        if (hud_user_overrides_.save(hud_user_file_, &err)) {
            hud_unsaved_ = false;
            hud_status_ = "saved " + std::to_string(hud_user_overrides_.items.size()) +
                          " override(s); tools/hud_promote.py moves them into the port";
            std::printf("dreamcomp: HUD overrides saved to %s\n", hud_user_file_.string().c_str());
        } else {
            hud_status_ = "save failed: " + err;
            std::fprintf(stderr, "dreamcomp: %s\n", err.c_str());
        }
    }

    // --- the in-game menu (docs/FRONTEND.md) ---
    bool wants_overlay() override {
#ifdef DREAMCOMP_WITH_FRONTEND
        const char* off = std::getenv("DREAMCOMP_NO_OVERLAY");
        if (off && *off && *off != '0')
            return false;
        if (!overlay_) {
            frontend::OverlayContext oc;
            oc.settings = &g_settings;
            oc.port = g_port;
            oc.config = config_path_;
            oc.exe_dir = exe_dir_;
            oc.version = signature();
            oc.applied = [this] { apply_live(); };
            // The F1 HUD editor (src/frontend/hud_editor.cpp). hud_edit and hud_save are run on
            // the game thread by the overlay (posted), the snapshot is handed over under a mutex.
            oc.hud_watch = [this](bool on) { hud_watch_ = on; };
            oc.hud_snapshot = [this](hud::Snapshot& out) {
                std::lock_guard<std::mutex> lock(hud_mutex_);
                if (!hud_snapshot_ready_)
                    return false;
                out = hud_snapshot_;
                return true;
            };
            oc.hud_edit = [this](const hud::Box& box, hud::Edit edit) { hud_edit(box, edit); };
            oc.hud_save = [this] { hud_save(); };
            oc.hud_pause = [this](bool on) { hud_paused_ = on; };
            oc.hud_set = [this](const hud::Box& box, const std::string& v) { hud_set(box, v); };
            overlay_ = std::make_unique<frontend::Overlay>(oc);
        }
        return true;
#else
        return false;
#endif
    }
#ifdef DREAMCOMP_WITH_FRONTEND
    bool on_event(const void* ev) override { return overlay_ && overlay_->on_event(ev); }
    bool overlay_open() override { return overlay_ && overlay_->is_open(); }
    // The HUD editor's pause (P key / Pause button): the game holds at its vblank and the last
    // frame is redrawn with each HUD change (host_ext.h guest_paused).
    // In a headset the menu holds the game too: nobody can fight and read a panel in front of them.
    bool guest_paused() override {
        dream::host::VrView v;
        const auto& hc = dream::host::host_controls();
        return hud_paused_.load(std::memory_order_relaxed) ||
               (overlay_ && overlay_->menu_open() && hc.vr_view && hc.vr_view(v));
    }
    void on_paused_tick() override {
        if (overlay_)
            overlay_->on_paused_tick();
    }
    const std::uint32_t* overlay_image(unsigned vw, unsigned vh, bool& changed) override {
#ifdef DREAMCOMP_WITH_FRONTEND
        if (overlay_)
            return overlay_->render_window(vw, vh, changed);
#endif
        (void)vw, (void)vh;
        changed = false;
        return nullptr;
    }

    void draw_overlay(std::uint32_t* rgba, unsigned w, unsigned h, unsigned vw,
                      unsigned vh) override {
        if (overlay_)
            overlay_->draw(rgba, w, h, vw, vh);
    }
#endif

    // After Apply in the in-game menu: what can change without a restart does so now (fit, HUD,
    // rumble, fullscreen). Everything else is marked "Next start" in the menu.
    void apply_live() {
        // Always on: a widened picture never stretches the HUD (Daniel's rule).
        // DREAMCOMP_NO_HUD_FIX=1 shows the stretched HUD, for comparison.
        hud_fix_ = std::getenv("DREAMCOMP_NO_HUD_FIX") == nullptr;
        hud_edges_ = g_settings.get("hud_layout", "edges") != "center";
        // `sharp_2d` (default true): 1:1 2D quads point sampled, as the console showed them at 1x
        // (include/dreamcomp/sharp2d.h). DREAMCOMP_NO_SHARP_2D=1 forces it off, for comparison.
        sharp_2d_ = g_settings.get_bool("sharp_2d", true) &&
                    std::getenv("DREAMCOMP_NO_SHARP_2D") == nullptr;
        apply_presentation();
        auto& hc = dream::host::host_controls();
        if (hc.set_rumble)
            hc.set_rumble(static_cast<float>(std::clamp(g_settings.get_int("rumble", 100), 0, 100)) /
                          100.0f);
        dream::host::VrView view;
        if (const std::string vr = g_settings.get("vr");
            hc.vr_view && hc.vr_view(view) && vr_on_setting()) {
            view.stereo = vr != "flat";
            view.immerse = vr == "immersive";
            hc.set_vr_view(view);
        }
        if (hc.set_volume)
            hc.set_volume(static_cast<float>(std::clamp(g_settings.get_int("volume", 100), 0, 100)) /
                          100.0f);
        if (hc.set_soft_clip)
            hc.set_soft_clip(g_settings.get("clip", "hard") == "soft");
        // Resolution: the render target is rebuilt at the next vblank (no restart).
        if (hc.set_render_scale)
            hc.set_render_scale(static_cast<unsigned>(std::clamp(g_settings.get_int("scale", 2), 1, 8)));
        if (hc.set_fullscreen && hc.fullscreen &&
            hc.fullscreen() != g_settings.get_bool("fullscreen", false))
            hc.set_fullscreen(g_settings.get_bool("fullscreen", false));
        launch_dirty_ = false;  // the file now holds what is in effect
        std::printf("dreamcomp: applied in game: aspect %s, hud %s/%s, rumble %d%%, fullscreen %s\n",
                    expanded_aspect() ? "expanded" : "original", hud_fix_ ? "on" : "off",
                    hud_edges_ ? "edges" : "center", g_settings.get_int("rumble", 100),
                    g_settings.get_bool("fullscreen", false) ? "on" : "off");
    }

    // The headset's screen as the player left it (menu or right stick) goes to the settings file
    // once it has been still for a second. Written to the file alone, so choices made on this
    // run's command line (--set) stay out of it.
    static bool vr_on_setting() {
        const std::string vr = g_settings.get("vr");
        return vr == "flat" || vr == "immersive" || g_settings.get_bool("vr", false);
    }
    void keep_vr_view(bool now) {
        const auto& hc = dream::host::host_controls();
        dream::host::VrView v;
        if (!hc.vr_view || !hc.vr_view(v))
            return;
        if (!vr_seen_) {
            vr_seen_ = true;
            vr_kept_ = vr_last_ = v;
            return;
        }
        const bool still = v == vr_last_;
        vr_last_ = v;
        v.stereo = vr_kept_.stereo;  // VR mode is saved by Apply
        v.immerse = vr_kept_.immerse;
        if ((!still && !now) || v == vr_kept_)
            return;
        Settings file;
        file.load(g_settings.file());
        auto put = [&](const char* key, const char* fmt, double value, bool changed) {
            if (!changed)
                return;
            char buf[32];
            std::snprintf(buf, sizeof buf, fmt, value);
            file.set(key, buf);
            g_settings.set(key, buf);
        };
        put("vr_size", "%.2f", v.size, v.size != vr_kept_.size);
        put("vr_distance", "%.2f", v.distance, v.distance != vr_kept_.distance);
        put("vr_depth", "%.0f", v.depth * 100.0, v.depth != vr_kept_.depth);
        if (v.follow != vr_kept_.follow) {
            file.set("vr_camera", v.follow ? "follow" : "steps");
            g_settings.set("vr_camera", v.follow ? "follow" : "steps");
        }
        if (v.smooth != vr_kept_.smooth) {
            file.set("vr_rate", v.smooth ? "headset" : "game");
            g_settings.set("vr_rate", v.smooth ? "headset" : "game");
        }
        vr_kept_ = v;
        if (!file.save())
            std::fprintf(stderr, "dreamcomp: could not write %s\n", file.file().string().c_str());
    }
    bool vr_seen_ = false;
    dream::host::VrView vr_kept_, vr_last_;

    void on_stop(dream::System& sys, const char* why) override {
        keep_vr_view(true);
#ifdef DREAMCOMP_WITH_FRONTEND
        overlay_.reset();
#endif
        if (hud_corrected_)
            std::printf("dreamcomp: widescreen HUD: %llu primitives corrected\n",
                        static_cast<unsigned long long>(hud_corrected_));
        if (sharpened_)
            std::printf("dreamcomp: sharp 2D: %llu one-texel-per-pixel quads point sampled\n",
                        static_cast<unsigned long long>(sharpened_));
        (void)sys, (void)why;
        if (save_on_exit_ || (g_settings.dirty() && !launch_dirty_))
            g_settings.save();
    }

private:
    static bool widescreen() { return target_aspect() > 4.0f / 3.0f + 0.01f; }

    static void apply_presentation() {
#ifdef DREAMCOMP_HAS_PRESENTER
        auto& o = dream::render::vk::present_options();
        // Never stretched or cropped: the picture keeps its shape and the rest of the window is
        // black (with Expanded the shapes match, so there are no bars).
        o.fit = dream::render::vk::PresentOptions::Fit::Letterbox;
        // The render target already has the picture's shape: show it as is.
        o.display_aspect = 0.0f;
#endif
    }

    bool save_on_exit_ = false;
    std::filesystem::path config_path_, exe_dir_;
    std::uint64_t vblanks_ = 0;
#ifdef DREAMCOMP_WITH_FRONTEND
    std::unique_ptr<frontend::Overlay> overlay_;
#endif
    bool hud_fix_ = true, hud_edges_ = true;
    float settle_aspect_ = 0.0f;
    unsigned settle_ = 0;
    std::uint64_t hud_corrected_ = 0;
    std::uint64_t sharpened_ = 0;
    bool sharp_2d_ = true;
    // HUD overrides: the port's (read only), the player's (edited with F1), and both in order.
    hud::Overrides hud_port_overrides_, hud_user_overrides_, hud_overrides_;
    std::filesystem::path hud_port_file_, hud_user_file_;
    bool hud_unsaved_ = false;
    std::string hud_status_;
    std::atomic<bool> hud_watch_{false};
    std::atomic<bool> hud_paused_{false};
    std::uint64_t hud_snap_seq_ = 0;
    std::mutex hud_mutex_;  // hud_snapshot_ for the overlay thread
    hud::Snapshot hud_snapshot_;
    bool hud_snapshot_ready_ = false;
    bool launch_dirty_ = false;
};

Core g_core;
dream::host::Register g_reg_core(g_core);

}  // namespace

const PortInfo* port() { return g_port; }

void set_port_version(const char* version) { port_version_ref() = version ? version : ""; }

namespace {
const unsigned char* g_icon_png = nullptr;
std::size_t g_icon_size = 0;
}  // namespace
void set_port_icon(const unsigned char* png, std::size_t size) {
    g_icon_png = png;
    g_icon_size = size;
}
bool port_icon(const unsigned char** png, std::size_t* size) {
    if (!g_icon_png || !g_icon_size)
        return false;
    *png = g_icon_png;
    *size = g_icon_size;
    return true;
}
Settings& settings() { return g_settings; }

RegisterPort::RegisterPort(const PortInfo& info) { g_port = &info; }

}  // namespace dreamcomp
