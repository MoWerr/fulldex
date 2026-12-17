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
print("patched")
