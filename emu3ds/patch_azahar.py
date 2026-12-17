# FullDex's changes to Azahar's libretro core: the free camera (fulldex_set_freecam) and cheats (retro_cheat_set).
import re, sys
root = sys.argv[1]
p = root + "/src/CMakeLists.txt"
s = open(p).read()
if "FULLDEX_FREECAM" not in s:
    s = s.replace("if(ENABLE_FREECAM)\n    add_compile_definitions(ENABLE_FREECAM)\nendif()",
                  "if(ENABLE_FREECAM)\n    add_compile_definitions(ENABLE_FREECAM)\nendif()\n"
                  "# FullDex: the free camera in the libretro core too, set by fulldex_set_freecam instead of the RPC server\n"
                  "option(FULLDEX_FREECAM \"FullDex: free camera in the libretro core\" OFF)\n"
                  "if(FULLDEX_FREECAM)\n    add_compile_definitions(ENABLE_FREECAM)\nendif()")
    assert "FULLDEX_FREECAM" in s, "CMake hook not found"
    open(p, "w").write(s)
p = root + "/src/citra_libretro/citra_libretro.cpp"
s = open(p).read()
if "fulldex_set_freecam" not in s:
    s = s.replace("void retro_cheat_reset() {}\n", "")
    s = s.replace("void retro_cheat_set(unsigned index, bool enabled, const char* code) {}\n", "")
    s += r'''
// FullDex: Gateway cheats from the frontend (codes joined by '+', each "XXXXXXXX YYYYYYYY").
void retro_cheat_reset() {
    auto& system = Core::System::GetInstance();
    if (!system.IsPoweredOn())
        return;
    auto& engine = system.CheatEngine();
    while (!engine.GetCheats().empty())
        engine.RemoveCheat(0);
}

void retro_cheat_set(unsigned index, bool enabled, const char* code) {
    auto& system = Core::System::GetInstance();
    if (!system.IsPoweredOn() || code == nullptr)
        return;
    std::string text = code;
    for (char& c : text)
        if (c == '+')
            c = '\n';
    auto cheat = std::make_shared<Cheats::GatewayCheat>("FullDex " + std::to_string(index), text, "");
    cheat->SetEnabled(enabled);
    system.CheatEngine().AddCheat(std::move(cheat));
}

// FullDex: Azahar's free camera, a transform applied to every vertex's clip-space position
// (column-major, as GLSL takes it); skip_2d leaves 2D elements (w of about 1) as they are.
extern "C" RETRO_API void fulldex_set_freecam(const float* matrix, int skip_2d) {
#ifdef ENABLE_FREECAM
    auto& system = Core::System::GetInstance();
    if (!system.IsPoweredOn() || matrix == nullptr)
        return;
    std::array<f32, 16> values;
    std::memcpy(values.data(), matrix, sizeof(values));
    system.GPU().SetFreeCam(values, skip_2d != 0);
#else
    (void)matrix;
    (void)skip_2d;
#endif
}
'''
    if '#include "core/cheats/gateway_cheat.h"' not in s:
        s = s.replace('#include "citra_libretro/core_settings.h"', '#include "citra_libretro/core_settings.h"\n#include "core/cheats/cheats.h"\n#include "core/cheats/gateway_cheat.h"', 1)
    assert "core/cheats/gateway_cheat.h" in s, "include hook not found"
    open(p, "w").write(s)
p = root + "/CMakeLists.txt"
s = open(p).read()
s = s.replace('if (CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND MINGW)\n', 'if (CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND MINGW AND LIBTYPE) # FullDex: MXE only\n')
open(p, "w").write(s)
# FullDex: HD texture packs from the folder FullDex keeps them in (FULLDEX_TEXTURES, the pack's own folder),
# else Azahar's load/textures/<title id>.
p = root + "/src/video_core/custom_textures/custom_tex_manager.cpp"
s = open(p).read()
if "FULLDEX_TEXTURES" not in s:
    old = 'fmt::format("{}textures/{:016X}/", GetUserPath(FileUtil::UserPath::LoadDir), title_id)'
    assert s.count(old) >= 2, "texture paths not found"
    s = s.replace(old, "FullDexTexturesPath(title_id)")
    hook = '#include "video_core/custom_textures/custom_tex_manager.h"\n'
    assert hook in s
    s = s.replace(hook, hook + """#include <cstdlib>

namespace {
// FullDex: the HD texture pack FullDex gives (FULLDEX_TEXTURES), else Azahar's own folder for the game.
std::string FullDexTexturesPath(u64 title_id) {
    if (const char* p = std::getenv("FULLDEX_TEXTURES"); p && *p) {
        std::string s = p;
        if (s.back() != '/' && s.back() != '\\\\')
            s += '/';
        return s;
    }
    return fmt::format("{}textures/{:016X}/", FileUtil::GetUserPath(FileUtil::UserPath::LoadDir), title_id);
}
} // namespace
""", 1)
    open(p, "w").write(s)

# FullDex: which textures the game draws with, by a hash of their bytes (the same hash FullDex's 3DS
# program, omega-nx, keeps: zakuro_gpu's fingerprint), so FullDex can tell a battle's menus apart as the
# built games do (battle.rs's markers) without reading pictures back. Off until the frontend watches.
p = root + "/src/video_core/fulldex_sights.h"
open(p, "w").write(r"""// FullDex: textures drawn with lately, by the hash of their bytes (see citra_libretro.cpp's fulldex_watch).
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace FullDexSights {

struct Watch {
    uint64_t hash;
    uint32_t width, height;
    uint64_t last;   // the frame last drawn with (0: never)
    uint32_t now;    // draws with it in that frame
};

inline std::atomic<bool> active{false};
inline std::atomic<uint64_t> epoch{1};
// draws with a texture on the bottom screen (its viewport 320 rows of the sideways buffer): this frame's, the last frame's
inline std::atomic<bool> on_bottom{false};
inline std::atomic<uint32_t> bottom_now{0}, bottom_last{0};
inline std::mutex lock;
inline std::vector<Watch> watched;
// (each texture hashed once a frame: its address and shape, the frame, the hash)
inline std::unordered_map<uint64_t, std::pair<uint64_t, uint64_t>> hashed;

// omega-nx's fingerprint (zakuro_gpu raster.rs): four running hashes side by side, then the rest
inline uint64_t Fingerprint(const uint8_t* bytes, size_t n) {
    constexpr uint64_t K = 0x517CC1B727220A95ull;
    auto step = [](uint64_t h, uint64_t w) { return ((h << 5) | (h >> 59)) ^ w; };
    auto mul = [&](uint64_t h, uint64_t w) { return step(h, w) * K; };
    uint64_t lanes[4] = {static_cast<uint64_t>(n), 1, 2, 3};
    const size_t blocks = n / 32;
    for (size_t b = 0; b < blocks; b++) {
        for (int l = 0; l < 4; l++) {
            uint64_t w;
            std::memcpy(&w, bytes + b * 32 + l * 8, 8);
            lanes[l] = mul(lanes[l], w);
        }
    }
    uint64_t h = 0;
    for (int l = 0; l < 4; l++)
        h = mul(h, lanes[l]);
    for (size_t i = blocks * 32; i < n; i++)
        h = mul(h, bytes[i]);
    return h;
}

// bits a texel of each PICA texture format takes (RGBA8 RGB8 RGB5A1 RGB565 RGBA4 IA8 RG8 I8 A8 IA4 I4 A4 ETC1 ETC1A4)
inline uint32_t Bits(uint32_t format) {
    static const uint32_t bits[14] = {32, 24, 16, 16, 16, 16, 16, 8, 8, 8, 4, 4, 4, 8};
    return format < 14 ? bits[format] : 0;
}

// a texture bound for a draw: data its bytes in memory (nullptr: not mapped)
template <class Memory>
inline void Saw(Memory& memory, uint32_t addr, uint32_t width, uint32_t height, uint32_t format) {
    if (on_bottom.load(std::memory_order_relaxed))
        bottom_now.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard<std::mutex> g(lock);
    bool wanted = false;
    for (const Watch& w : watched)
        if (w.width == width && w.height == height) {
            wanted = true;
            break;
        }
    if (!wanted)
        return;
    const uint64_t now = epoch.load(std::memory_order_relaxed);
    const uint64_t key = (static_cast<uint64_t>(addr) << 24) ^ (static_cast<uint64_t>(width) << 12) ^ height ^ (static_cast<uint64_t>(format) << 60);
    uint64_t hash;
    auto it = hashed.find(key);
    if (it != hashed.end() && it->second.first == now) {
        hash = it->second.second;
    } else {
        const size_t size = static_cast<size_t>(width) * height * Bits(format) / 8;
        const uint8_t* data = size ? memory.GetPhysicalPointer(addr) : nullptr;
        if (data == nullptr || memory.GetPhysicalPointer(addr + static_cast<uint32_t>(size) - 1) == nullptr)
            return;
        hash = Fingerprint(data, size);
        if (hashed.size() > 4096)
            hashed.clear();
        hashed[key] = {now, hash};
    }
    for (Watch& w : watched)
        if (w.hash == hash) {
            if (w.last != now) {
                w.last = now;
                w.now = 0;
            }
            w.now++;
        }
}

} // namespace FullDexSights
""")
p = root + "/src/video_core/rasterizer_cache/rasterizer_cache.h"
s = open(p).read()
if "FullDexSights" not in s:
    old = """    const auto info = Pica::Texture::TextureInfo::FromPicaRegister(config.config, config.format);
    const u32 max_level = MipLevels(info.width, info.height, config.config.lod.max_level) - 1;
    const SurfaceId surface_id = GetTextureSurface(info, max_level);"""
    assert old in s, "texture hook not found"
    s = s.replace(old, """    const auto info = Pica::Texture::TextureInfo::FromPicaRegister(config.config, config.format);
    // FullDex: the textures the game draws with, for the battle buttons (fulldex_sights.h)
    if (FullDexSights::active.load(std::memory_order_relaxed) && info.physical_address != 0) {
        FullDexSights::Saw(memory, info.physical_address, info.width, info.height,
                           static_cast<u32>(info.format));
    }
    const u32 max_level = MipLevels(info.width, info.height, config.config.lod.max_level) - 1;
    const SurfaceId surface_id = GetTextureSurface(info, max_level);""")
    first_include = s.index("#include")
    s = s[:first_include] + '#include "video_core/fulldex_sights.h"\n' + s[first_include:]
    open(p, "w").write(s)
p = root + "/src/video_core/rasterizer_cache/rasterizer_cache.h"
s = open(p).read()
if "FullDexSights::on_bottom" not in s:
    old = """    const auto viewport_rect = regs.rasterizer.GetViewportRect();
    const Common::Rectangle<u32> viewport_clamped = {"""
    assert old in s, "framebuffer hook not found"
    s = s.replace(old, """    const auto viewport_rect = regs.rasterizer.GetViewportRect();
    // FullDex: a draw for the bottom screen (fulldex_sights.h)
    FullDexSights::on_bottom.store(std::abs(viewport_rect.top - viewport_rect.bottom) == 320,
                                   std::memory_order_relaxed);
    const Common::Rectangle<u32> viewport_clamped = {""", 1)
    open(p, "w").write(s)
p = root + "/src/citra_libretro/citra_libretro.cpp"
s = open(p).read()
if "fulldex_watch" not in s:
    s = s.replace('#include "citra_libretro/core_settings.h"', '#include "citra_libretro/core_settings.h"\n#include "video_core/fulldex_sights.h"', 1)
    s += r"""
// FullDex: textures to watch for (hash, width, height each), none to stop; fulldex_seen gives the frame each
// was last drawn with and how often then, fulldex_tick counts a frame (call it after each retro_run).
extern "C" RETRO_API void fulldex_watch(const uint64_t* hashes, const uint32_t* sizes, int n) {
    std::lock_guard<std::mutex> g(FullDexSights::lock);
    FullDexSights::watched.clear();
    FullDexSights::hashed.clear();
    for (int i = 0; i < n; i++)
        FullDexSights::watched.push_back({hashes[i], sizes[i * 2], sizes[i * 2 + 1], 0, 0});
    FullDexSights::active.store(n > 0);
}

extern "C" RETRO_API uint64_t fulldex_seen(uint64_t* last, uint32_t* times, int n) {
    std::lock_guard<std::mutex> g(FullDexSights::lock);
    for (int i = 0; i < n && i < static_cast<int>(FullDexSights::watched.size()); i++) {
        last[i] = FullDexSights::watched[i].last;
        if (times)
            times[i] = FullDexSights::watched[i].now;
    }
    return FullDexSights::epoch.load();
}

extern "C" RETRO_API uint64_t fulldex_tick() {
    return FullDexSights::epoch.fetch_add(1) + 1;
}
"""
    open(p, "w").write(s)
s = open(p).read()
if "fulldex_bottom_count" not in s:
    s = s.replace("""extern "C" RETRO_API uint64_t fulldex_tick() {
    return FullDexSights::epoch.fetch_add(1) + 1;
}""", """extern "C" RETRO_API uint64_t fulldex_tick() {
    FullDexSights::bottom_last.store(FullDexSights::bottom_now.exchange(0));
    return FullDexSights::epoch.fetch_add(1) + 1;
}

// FullDex: draws with a texture the bottom screen had in the last frame (a battle's dimmed menu between turns: few)
extern "C" RETRO_API uint32_t fulldex_bottom_count() {
    return FullDexSights::bottom_last.load();
}""")
    open(p, "w").write(s)

print("patched")
