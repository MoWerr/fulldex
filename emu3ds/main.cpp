// FullDex 3DS Emulator: Play (Emulator) for the 3DS games.
// A small libretro host for Azahar's core (azahar_libretro), started by FullDex the way the native 3DS
// games are: its own window, the player's save kept in step with FullDex's saves folder, FullDex's
// controls (ZR held fast forward, L3 swaps the screens, right stick the free camera, R3 resets it).
// GPL v3, as FullDex and Azahar.
#include <SDL.h>
#include <SDL_opengl.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include "libretro.h"
#ifdef _WIN32
#include <windows.h>
#define DLOPEN(p) (void*)LoadLibraryW(std::filesystem::u8path(p).wstring().c_str())
#define DLSYM(h, n) (void*)GetProcAddress((HMODULE)(h), n)
#else
#include <dlfcn.h>
#define DLOPEN(p) dlopen((p), RTLD_NOW)
#define DLSYM(h, n) dlsym((h), n)
#endif

namespace fs = std::filesystem;

// ---- the core's entry points
static struct
{
    void (*init)();
    void (*deinit)();
    void (*set_environment)(retro_environment_t);
    void (*set_video_refresh)(retro_video_refresh_t);
    void (*set_audio_sample)(retro_audio_sample_t);
    void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
    void (*set_input_poll)(retro_input_poll_t);
    void (*set_input_state)(retro_input_state_t);
    void (*get_system_av_info)(retro_system_av_info*);
    bool (*load_game)(const retro_game_info*);
    void (*unload_game)();
    void (*run)();
    size_t (*serialize_size)();
    bool (*serialize)(void*, size_t);
    bool (*unserialize)(const void*, size_t);
    void (*cheat_set)(unsigned, bool, const char*);
    void (*fulldex_freecam)(const float*, int); // (FullDex's own core build: Azahar's free camera transform)
} core;

// ---- settings from the command line
static std::string g_rom, g_data, g_save, g_title = "FullDex", g_states, g_cheats;
static bool g_mute = false, g_fullscreen = false;
static std::string g_shot;       // (tests: a picture of the window, taken at g_shotAt seconds)
static double g_shotAt = 0, g_quitAt = 0;
static std::string g_shot2; static double g_shot2At = 0;           // (a second picture)
static double g_camAt = 0; static float g_camYaw = 0, g_camPitch = 0; // (tests: the free camera turned at a time)
struct CamTest { double at; float yaw, pitch, pivot, pivotY, fov, rot; std::string shot; bool done; };
static std::vector<CamTest> g_camTests;                              // (tests: "at:yaw:pitch:pivot:pivotY:fov:rot:picture;...")
struct Press { double at; unsigned id; };
static std::vector<Press> g_presses;                                 // (tests: buttons pressed at times, 0.2 s each)
static double g_now = 0;                                             // (seconds since the first frame)
static int g_scale = 3;          // (3x, 1200x720, unless FullDex says otherwise)
static std::string g_layout = "single_screen";

// ---- the core's options: their defaults, then FullDex's own choices on top
static std::map<std::string, std::string> g_opts;
static std::map<std::string, std::string> g_force;
static bool g_optsChanged = true;

// ---- video
static SDL_Window* g_win = nullptr;
static SDL_GLContext g_gl = nullptr;
static retro_hw_render_callback g_hw {};
static GLuint g_fbo = 0, g_tex = 0, g_rb = 0;
static int g_fbW = 0, g_fbH = 0;      // (the framebuffer made for the core: its largest size)
static int g_lastW = 400, g_lastH = 240; // (the last frame's size)
static bool g_frameValid = false;
static SDL_Rect g_view {};            // (where the frame is in the window, for the mouse)

// ---- audio
static SDL_AudioDeviceID g_audio = 0;
static int g_rate = 32728;

// ---- input
static SDL_GameController* g_pad = nullptr;
static bool g_fast = false;
static bool g_quit = false;

// ---- free camera (FullDex's spec: low behind, right stick turns and tilts, R3 resets, no swing)
static bool g_camOn = false;
static float g_yaw = 0, g_pitch = 0, g_dist = 0;
static float g_fov = 60.0f, g_near = 1.0f, g_far = 2000.0f, g_pivot = 30.0f; // (per game, below)
static float g_rot = 1.0f;   // (the 3DS draws its screens turned a quarter: clip x and y swapped, this way round)
static float g_pivotY = -0.3f; // (where the player stands on the screen, -1 bottom to 1 top: the camera turns about them)

// GL entry points used here (SDL gives them)
typedef void (APIENTRY* PFN_GenFramebuffers)(GLsizei, GLuint*);
typedef void (APIENTRY* PFN_BindFramebuffer)(GLenum, GLuint);
typedef void (APIENTRY* PFN_FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef void (APIENTRY* PFN_GenRenderbuffers)(GLsizei, GLuint*);
typedef void (APIENTRY* PFN_BindRenderbuffer)(GLenum, GLuint);
typedef void (APIENTRY* PFN_RenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
typedef void (APIENTRY* PFN_FramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
typedef void (APIENTRY* PFN_BlitFramebuffer)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
typedef GLenum (APIENTRY* PFN_CheckFramebufferStatus)(GLenum);
static PFN_GenFramebuffers pGenFramebuffers;
static PFN_BindFramebuffer pBindFramebuffer;
static PFN_FramebufferTexture2D pFramebufferTexture2D;
static PFN_GenRenderbuffers pGenRenderbuffers;
static PFN_BindRenderbuffer pBindRenderbuffer;
static PFN_RenderbufferStorage pRenderbufferStorage;
static PFN_FramebufferRenderbuffer pFramebufferRenderbuffer;
static PFN_BlitFramebuffer pBlitFramebuffer;
static PFN_CheckFramebufferStatus pCheckFramebufferStatus;
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_RENDERBUFFER 0x8D41
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif

static FILE* g_log = nullptr; // (--log: a file, as FullDex keeps game.log; else stderr)
static FILE* LogFile() { return g_log ? g_log : stderr; }
static void Log(const char* fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    vfprintf(LogFile(), fmt, a);
    va_end(a);
    fflush(LogFile());
}

static void RETRO_CALLCONV CoreLog(enum retro_log_level level, const char* fmt, ...)
{
    if (level < RETRO_LOG_INFO) return;
    static const char* names[] = { "debug", "info", "warn", "error" };
    fprintf(LogFile(), "[azahar %s] ", names[level & 3]);
    va_list a;
    va_start(a, fmt);
    vfprintf(LogFile(), fmt, a);
    va_end(a);
    fflush(LogFile());
}

// ---- framebuffer for the core (its largest size, so a layout or resolution change needs no new one)
static void MakeFramebuffer(int w, int h)
{
    if (g_fbo && w <= g_fbW && h <= g_fbH) return;
    g_fbW = w; g_fbH = h;
    if (!g_fbo) pGenFramebuffers(1, &g_fbo);
    if (!g_tex) glGenTextures(1, &g_tex);
    if (!g_rb) pGenRenderbuffers(1, &g_rb);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    pBindRenderbuffer(GL_RENDERBUFFER, g_rb);
    pRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    pBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
    pFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_tex, 0);
    pFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, g_rb);
    if (pCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) Log("[emu3ds] framebuffer %dx%d not complete\n", w, h);
    pBindFramebuffer(GL_FRAMEBUFFER, 0);
    Log("[emu3ds] framebuffer %dx%d\n", w, h);
}

static uintptr_t RETRO_CALLCONV CurrentFramebuffer() { return g_fbo; }
static retro_proc_address_t RETRO_CALLCONV ProcAddress(const char* sym) { return (retro_proc_address_t)SDL_GL_GetProcAddress(sym); }

// ---- the environment
static bool RETRO_CALLCONV Environment(unsigned cmd, void* data)
{
    switch (cmd & ~RETRO_ENVIRONMENT_EXPERIMENTAL)
    {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((retro_log_callback*)data)->log = CoreLog;
        return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool*)data = true;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(retro_pixel_format*)data == RETRO_PIXEL_FORMAT_XRGB8888;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
    {
        static std::string dir;
        dir = g_data;
        *(const char**)data = dir.c_str();
        return true;
    }
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
        *(unsigned*)data = RETRO_HW_CONTEXT_OPENGL_CORE;
        return true;
    case RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT:
        return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER:
    {
        retro_hw_render_callback* cb = (retro_hw_render_callback*)data;
        if (cb->context_type != RETRO_HW_CONTEXT_OPENGL_CORE && cb->context_type != RETRO_HW_CONTEXT_OPENGL) return false;
        cb->get_current_framebuffer = CurrentFramebuffer;
        cb->get_proc_address = ProcAddress;
        g_hw = *cb;
        return true;
    }
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
        *(unsigned*)data = 2;
        return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
    {
        const retro_core_options_v2* o = (const retro_core_options_v2*)data;
        for (const retro_core_option_v2_definition* d = o ? o->definitions : nullptr; d && d->key; d++)
            g_opts[d->key] = d->default_value ? d->default_value : (d->values[0].value ? d->values[0].value : "");
        for (auto& f : g_force) g_opts[f.first] = f.second;
        return true;
    }
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
    {
        for (const retro_core_option_definition* d = (const retro_core_option_definition*)data; d && d->key; d++)
            g_opts[d->key] = d->default_value ? d->default_value : (d->values[0].value ? d->values[0].value : "");
        for (auto& f : g_force) g_opts[f.first] = f.second;
        return true;
    }
    case RETRO_ENVIRONMENT_SET_VARIABLES:
    {
        for (const retro_variable* v = (const retro_variable*)data; v && v->key; v++)
        {
            // ("Name; first|second|...": the first is the default)
            std::string s = v->value ? v->value : "";
            const size_t semi = s.find("; ");
            if (semi != std::string::npos) s = s.substr(semi + 2);
            const size_t bar = s.find('|');
            g_opts[v->key] = bar == std::string::npos ? s : s.substr(0, bar);
        }
        for (auto& f : g_force) g_opts[f.first] = f.second;
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE:
    {
        retro_variable* v = (retro_variable*)data;
        const auto it = g_opts.find(v->key ? v->key : "");
        v->value = it == g_opts.end() ? nullptr : it->second.c_str();
        return it != g_opts.end();
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool*)data = g_optsChanged;
        g_optsChanged = false;
        return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY:
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
        return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE:
        Log("[emu3ds] message: %s\n", ((const retro_message*)data)->msg);
        return true;
    case RETRO_ENVIRONMENT_SHUTDOWN:
        g_quit = true;
        return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
        return true;
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
    case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK:
        return true;
    default:
        return false;
    }
}

// ---- video out: the frame drawn into the window, whole, centred, its aspect kept
static void RETRO_CALLCONV VideoRefresh(const void* data, unsigned w, unsigned h, size_t)
{
    if (data == RETRO_HW_FRAME_BUFFER_VALID) { g_lastW = (int)w; g_lastH = (int)h; g_frameValid = true; }
    else if (data) { g_lastW = (int)w; g_lastH = (int)h; } // (a duplicate is drawn again as it was)
}

static void Shot(const std::string& path);
static void SendCamera();
static void Present()
{
    int ww = 0, wh = 0;
    SDL_GL_GetDrawableSize(g_win, &ww, &wh);
    int winW = 0, winH = 0;
    SDL_GetWindowSize(g_win, &winW, &winH);
    pBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glViewport(0, 0, ww, wh);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (g_frameValid && g_lastW > 0 && g_lastH > 0)
    {
        const double s = std::min((double)ww / g_lastW, (double)wh / g_lastH);
        const int dw = (int)(g_lastW * s), dh = (int)(g_lastH * s);
        const int dx = (ww - dw) / 2, dy = (wh - dh) / 2;
        pBindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo);
        // (bottom-left origin, as the core draws: no flip)
        pBlitFramebuffer(0, 0, g_lastW, g_lastH, dx, dy, dx + dw, dy + dh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        pBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        const double k = ww ? (double)winW / ww : 1.0;
        g_view = { (int)(dx * k), (int)((wh - dy - dh) * k), (int)(dw * k), (int)(dh * k) };
    }
    static const Uint32 start = SDL_GetTicks();
    const double t = (SDL_GetTicks() - start) / 1000.0;
    g_now = t;
    if (!g_shot.empty() && g_shotAt > 0 && t >= g_shotAt) { Shot(g_shot); g_shotAt = 0; }
    if (!g_shot2.empty() && g_shot2At > 0 && t >= g_shot2At) { Shot(g_shot2); g_shot2At = 0; }
    for (CamTest& c : g_camTests)
        if (!c.done && t >= c.at)
        {
            c.done = true;
            g_camOn = true; g_yaw = c.yaw; g_pitch = c.pitch;
            if (c.pivot > 0) g_pivot = c.pivot;
            g_pivotY = c.pivotY;
            if (c.fov > 0) g_fov = c.fov;
            if (c.rot != 0) g_rot = c.rot;
            SendCamera();
            Log("[emu3ds] free camera %.2f %.2f, the player %.0f ahead, %.2f on the screen\n", g_yaw, g_pitch, g_pivot, g_pivotY);
        }
        else if (c.done && !c.shot.empty() && t >= c.at + 1.0) { Shot(c.shot); c.shot.clear(); }
    if (g_camAt > 0 && t >= g_camAt) { g_camOn = true; g_yaw = g_camYaw; g_pitch = g_camPitch; SendCamera(); g_camAt = 0; Log("[emu3ds] free camera turned %.2f, tilted %.2f\n", g_yaw, g_pitch); }
    if (g_quitAt > 0 && t >= g_quitAt) g_quit = true;
    SDL_GL_SwapWindow(g_win);
}

// ---- audio: queued, a little ahead; dropped while fast forwarding or muted
static size_t RETRO_CALLCONV AudioBatch(const int16_t* data, size_t frames)
{
    if (!g_audio || g_mute || g_fast) return frames;
    if (SDL_GetQueuedAudioSize(g_audio) < (Uint32)(g_rate * 4 / 5)) SDL_QueueAudio(g_audio, data, (Uint32)(frames * 4));
    return frames;
}
static void RETRO_CALLCONV AudioSample(int16_t, int16_t) {}

// ---- input
static const Uint8* g_keys = nullptr;
static bool Pad(SDL_GameControllerButton b) { return g_pad && SDL_GameControllerGetButton(g_pad, b); }
static int Axis(SDL_GameControllerAxis a) { return g_pad ? SDL_GameControllerGetAxis(g_pad, a) : 0; }
static bool Key(SDL_Scancode s) { return g_keys && g_keys[s]; }

static int16_t Joypad(unsigned id)
{
    for (const Press& p : g_presses) if (p.id == id && g_now >= p.at && g_now < p.at + 0.2) return 1;
    // (Nintendo's places: the bottom face button is B, the right one A, the left one Y, the top one X)
    switch (id)
    {
    case RETRO_DEVICE_ID_JOYPAD_A: return Pad(SDL_CONTROLLER_BUTTON_B) || Key(SDL_SCANCODE_X);
    case RETRO_DEVICE_ID_JOYPAD_B: return Pad(SDL_CONTROLLER_BUTTON_A) || Key(SDL_SCANCODE_Z);
    case RETRO_DEVICE_ID_JOYPAD_X: return Pad(SDL_CONTROLLER_BUTTON_Y) || Key(SDL_SCANCODE_S);
    case RETRO_DEVICE_ID_JOYPAD_Y: return Pad(SDL_CONTROLLER_BUTTON_X) || Key(SDL_SCANCODE_A);
    case RETRO_DEVICE_ID_JOYPAD_UP: return Pad(SDL_CONTROLLER_BUTTON_DPAD_UP) || Key(SDL_SCANCODE_UP);
    case RETRO_DEVICE_ID_JOYPAD_DOWN: return Pad(SDL_CONTROLLER_BUTTON_DPAD_DOWN) || Key(SDL_SCANCODE_DOWN);
    case RETRO_DEVICE_ID_JOYPAD_LEFT: return Pad(SDL_CONTROLLER_BUTTON_DPAD_LEFT) || Key(SDL_SCANCODE_LEFT);
    case RETRO_DEVICE_ID_JOYPAD_RIGHT: return Pad(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || Key(SDL_SCANCODE_RIGHT);
    case RETRO_DEVICE_ID_JOYPAD_L: return Pad(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) || Key(SDL_SCANCODE_Q);
    case RETRO_DEVICE_ID_JOYPAD_R: return Pad(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) || Key(SDL_SCANCODE_W);
    case RETRO_DEVICE_ID_JOYPAD_L2: return Axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000 || Key(SDL_SCANCODE_1);
    case RETRO_DEVICE_ID_JOYPAD_R2: return 0; // (ZR held: fast forward, as in FullDex's DS games)
    case RETRO_DEVICE_ID_JOYPAD_START: return Pad(SDL_CONTROLLER_BUTTON_START) || Key(SDL_SCANCODE_RETURN);
    case RETRO_DEVICE_ID_JOYPAD_SELECT: return Pad(SDL_CONTROLLER_BUTTON_BACK) || Key(SDL_SCANCODE_RSHIFT);
    case RETRO_DEVICE_ID_JOYPAD_L3: return Pad(SDL_CONTROLLER_BUTTON_LEFTSTICK) || Key(SDL_SCANCODE_TAB); // (swap screens)
    default: return 0;
    }
}

static int16_t RETRO_CALLCONV InputState(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (port != 0) return 0;
    switch (device)
    {
    case RETRO_DEVICE_JOYPAD:
        if (id == RETRO_DEVICE_ID_JOYPAD_MASK)
        {
            int16_t m = 0;
            for (unsigned i = 0; i < 16; i++) if (Joypad(i)) m |= (int16_t)(1 << i);
            return m;
        }
        return Joypad(id);
    case RETRO_DEVICE_ANALOG:
        if (index == RETRO_DEVICE_INDEX_ANALOG_LEFT)
        {
            int v = Axis(id == RETRO_DEVICE_ID_ANALOG_X ? SDL_CONTROLLER_AXIS_LEFTX : SDL_CONTROLLER_AXIS_LEFTY);
            if (!v)
            {
                // (no pad: I J K L for the circle pad)
                if (id == RETRO_DEVICE_ID_ANALOG_X) v = (Key(SDL_SCANCODE_L) - Key(SDL_SCANCODE_J)) * 32767;
                else v = (Key(SDL_SCANCODE_K) - Key(SDL_SCANCODE_I)) * 32767;
            }
            return (int16_t)std::max(-32767, std::min(32767, v));
        }
        if (index == RETRO_DEVICE_INDEX_ANALOG_RIGHT && !g_camOn) // (the C-stick, when the free camera has not taken the stick)
            return (int16_t)std::max(-32767, Axis(id == RETRO_DEVICE_ID_ANALOG_X ? SDL_CONTROLLER_AXIS_RIGHTX : SDL_CONTROLLER_AXIS_RIGHTY));
        return 0;
    case RETRO_DEVICE_POINTER:
    case RETRO_DEVICE_MOUSE:
    {
        int mx = 0, my = 0;
        const Uint32 b = SDL_GetMouseState(&mx, &my);
        if (id == RETRO_DEVICE_ID_POINTER_PRESSED) return (b & SDL_BUTTON_LMASK) ? 1 : 0;
        if (g_view.w <= 0 || g_view.h <= 0) return 0;
        if (id == RETRO_DEVICE_ID_POINTER_X) return (int16_t)std::max(-0x7fff, std::min(0x7fff, (int)((mx - g_view.x) * 0xfffe / g_view.w) - 0x7fff));
        if (id == RETRO_DEVICE_ID_POINTER_Y) return (int16_t)std::max(-0x7fff, std::min(0x7fff, (int)((my - g_view.y) * 0xfffe / g_view.h) - 0x7fff));
        return 0;
    }
    default:
        return 0;
    }
}
static void RETRO_CALLCONV InputPoll() {}

// ---- the free camera: the matrix in clip space is P * C^-1 * P^-1 (Azahar's azahar_freecam.py),
// C an orbit about a point ahead of the game's camera (where the player is, low behind them)
typedef float M4[16]; // (row-major here, sent column-major)
static void Mul(const M4 a, const M4 b, M4 o)
{
    M4 t;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
        {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[r * 4 + k] * b[k * 4 + c];
            t[r * 4 + c] = s;
        }
    memcpy(o, t, sizeof t);
}
static void Ident(M4 m) { memset(m, 0, sizeof(M4)); m[0] = m[5] = m[10] = m[15] = 1; }
static void Trans(M4 m, float x, float y, float z) { Ident(m); m[3] = x; m[7] = y; m[11] = z; }
static void RotX(M4 m, float a) { Ident(m); m[5] = cosf(a); m[6] = -sinf(a); m[9] = sinf(a); m[10] = cosf(a); }
static void RotY(M4 m, float a) { Ident(m); m[0] = cosf(a); m[2] = sinf(a); m[8] = -sinf(a); m[10] = cosf(a); }
static void Proj(M4 p, M4 inv, float fovDeg, float n, float f)
{
    // (the game's projection as guessed: right-handed, the top screen's 5:3, depth 0 to 1 once Azahar
    // has turned the 3DS's z round (gl_Position's -z))
    const float t = 1.0f / tanf(fovDeg * 3.14159265f / 360.0f), asp = 400.0f / 240.0f;
    const float a = f / (n - f), b = n * f / (n - f);
    memset(p, 0, sizeof(M4));
    p[0] = t / asp; p[5] = t; p[10] = a; p[11] = b; p[14] = -1;
    memset(inv, 0, sizeof(M4));
    inv[0] = asp / t; inv[5] = 1 / t; inv[11] = -1; inv[14] = 1 / b; inv[15] = a / b;
}
static void SendCamera()
{
    if (!core.fulldex_freecam) return;
    M4 out;
    if (!g_camOn || (g_yaw == 0 && g_pitch == 0 && g_dist == 0)) Ident(out);
    else
    {
        M4 p, pi, t1, ry, rx, t2, c;
        Proj(p, pi, g_fov, g_near, g_far);
        // (view space: the player g_pivot units ahead, g_pivotY down the screen; turn about them, tilt, step back by g_dist)
        const float py = g_pivotY * g_pivot * tanf(g_fov * 3.14159265f / 360.0f);
        Trans(t1, 0, py, -g_pivot);
        RotY(ry, g_yaw);
        RotX(rx, g_pitch);
        Trans(t2, 0, -py, g_pivot - g_dist);
        Mul(t1, ry, c); Mul(c, rx, c); Mul(c, t2, c);
        // (c moves the scene, the inverse of moving the camera: as turning the camera right turns the scene left)
        Mul(p, c, out); Mul(out, pi, out);
        // (the 3DS's screens are drawn turned a quarter, so its clip space has x and y swapped: turned to the
        // screen's way round first, then back)
        M4 q, qi;
        Ident(q); q[0] = 0; q[1] = g_rot; q[4] = -g_rot; q[5] = 0;
        Ident(qi); qi[0] = 0; qi[1] = -g_rot; qi[4] = g_rot; qi[5] = 0;
        Mul(qi, out, out); Mul(out, q, out);
    }
    float col[16];
    for (int r = 0; r < 4; r++) for (int k = 0; k < 4; k++) col[k * 4 + r] = out[r * 4 + k];
    core.fulldex_freecam(col, 1);
}

// ---- per-game: the free camera's guesses and the core's choices
static void GameSettings(const std::string& id)
{
    // (the game's camera as guessed for the free camera: its field of view and how far ahead the player stands.
    // Checked on Sun (the Pokemon League gate): the player stays where they are as the camera turns. X, Y, Omega
    // Ruby and Alpha Sapphire take the same until checked on their own.)
    g_fov = 45.0f; g_near = 10.0f; g_far = 5000.0f; g_pivot = 250.0f; g_pivotY = -0.3f;
    (void)id;
}

// ---- the player's save: FullDex's copy and the one the emulator keeps (Azahar's SD card), the newer one wins
static std::string TitleId(const std::string& rom)
{
    // (an NCSD (.3ds/.cci): the program id at 0x108; an NCCH (.cxi): at 0x118. As 16 hex digits.)
    std::ifstream f(fs::u8path(rom), std::ios::binary);
    unsigned char h[0x200] {};
    if (!f.read((char*)h, sizeof h)) return "";
    unsigned long long id = 0;
    if (!memcmp(h + 0x100, "NCSD", 4)) memcpy(&id, h + 0x108, 8);
    else if (!memcmp(h + 0x100, "NCCH", 4)) memcpy(&id, h + 0x118, 8);
    if (!id) return "";
    char s[17];
    snprintf(s, sizeof s, "%016llX", id);
    return s;
}
static std::string EmuSaveDir(const std::string& id)
{
    std::string low = id.substr(8);
    for (char& c : low) c = (char)tolower((unsigned char)c);
    std::string high = id.substr(0, 8);
    for (char& c : high) c = (char)tolower((unsigned char)c);
    return g_data + "/Azahar/sdmc/Nintendo 3DS/00000000000000000000000000000000/00000000000000000000000000000000/title/" +
           high + "/" + low + "/data/";
}
static bool ReadAll(const std::string& p, std::vector<char>& d)
{
    std::ifstream f(fs::u8path(p), std::ios::binary);
    if (!f) return false;
    d.assign(std::istreambuf_iterator<char>(f), {});
    return !d.empty();
}
static bool WriteAll(const std::string& p, const std::vector<char>& d)
{
    std::error_code ec;
    fs::create_directories(fs::u8path(p).parent_path(), ec);
    const std::string tmp = p + ".tmp";
    {
        std::ofstream f(fs::u8path(tmp), std::ios::binary | std::ios::trunc);
        if (!f.write(d.data(), (std::streamsize)d.size())) return false;
    }
    fs::rename(fs::u8path(tmp), fs::u8path(p), ec);
    return !ec;
}
static void SyncSave(const std::string& id, bool before)
{
    if (g_save.empty() || id.empty()) return;
    const std::string dir = EmuSaveDir(id), main = dir + "00000001/main", meta = dir + "00000001.metadata";
    std::vector<char> a, b;
    const bool hasEmu = ReadAll(main, a), hasCopy = ReadAll(g_save, b);
    if ((!hasEmu && !hasCopy) || (hasEmu && hasCopy && a == b)) return;
    std::error_code ec;
    const auto te = hasEmu ? fs::last_write_time(fs::u8path(main), ec) : fs::file_time_type::min();
    const auto tc = hasCopy ? fs::last_write_time(fs::u8path(g_save), ec) : fs::file_time_type::min();
    if (hasCopy && (!hasEmu || (before && tc > te)))
    {
        // (into the emulator: its save archive made as the game's would be, the first time)
        if (!fs::exists(fs::u8path(meta), ec))
        {
            static const char kFormat[16] = { 0, 0, 4, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
            WriteAll(meta, std::vector<char>(kFormat, kFormat + 16));
        }
        const bool ok = WriteAll(main, b);
        Log("[emu3ds] save copied into the emulator%s\n", ok ? "" : " (FAILED)");
    }
    else if (hasEmu && (!hasCopy || te > tc))
    {
        if (hasCopy) WriteAll(g_save + ".before-emulator", b);
        const bool ok = WriteAll(g_save, a);
        Log("[emu3ds] save copied to %s%s\n", g_save.c_str(), ok ? "" : " (FAILED)");
    }
}

// ---- save states: FullDex's slots folder, one file per slot
static std::string StatePath(int slot) { return g_states + "/" + TitleId(g_rom) + "-emu-" + std::to_string(slot) + ".state"; }
static void SaveState(int slot)
{
    if (g_states.empty() || !core.serialize_size) return;
    std::vector<char> d(core.serialize_size());
    if (!d.empty() && core.serialize(d.data(), d.size())) Log("[emu3ds] state %d %s\n", slot, WriteAll(StatePath(slot), d) ? "saved" : "NOT SAVED");
}
static void LoadState(int slot)
{
    std::vector<char> d;
    if (g_states.empty() || !ReadAll(StatePath(slot), d)) return;
    Log("[emu3ds] state %d %s\n", slot, core.unserialize(d.data(), d.size()) ? "loaded" : "NOT LOADED");
}

// ---- cheats: Gateway codes, one per line ("[Name]" lines start a cheat, "*" first marks one on)
static void LoadCheats()
{
    if (g_cheats.empty() || !core.cheat_set) return;
    std::ifstream f(fs::u8path(g_cheats));
    std::string line, code;
    bool on = false;
    unsigned n = 0;
    auto flush = [&]() { if (on && !code.empty()) core.cheat_set(n++, true, code.c_str()); code.clear(); };
    while (std::getline(f, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line[0] == '[' || line[0] == '*') { flush(); on = line[0] == '*'; continue; }
        if (!code.empty()) code += "+";
        code += line;
    }
    flush();
    if (n) Log("[emu3ds] %u cheats on\n", n);
}

// ---- tests: the window as a .bmp (what the player sees)
static void Shot(const std::string& path)
{
    int w = 0, h = 0;
    SDL_GL_GetDrawableSize(g_win, &w, &h);
    std::vector<unsigned char> px((size_t)w * h * 4), flip((size_t)w * h * 4);
    pBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    for (int y = 0; y < h; y++) memcpy(&flip[(size_t)y * w * 4], &px[(size_t)(h - 1 - y) * w * 4], (size_t)w * 4);
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(flip.data(), w, h, 32, w * 4, SDL_PIXELFORMAT_ABGR8888);
    if (s) { SDL_SaveBMP(s, path.c_str()); SDL_FreeSurface(s); Log("[emu3ds] picture %s\n", path.c_str()); }
}

static bool Load(void*& lib, const char* path)
{
    lib = DLOPEN(path);
    if (!lib) return false;
#define SYM(f, n) *(void**)&core.f = DLSYM(lib, n)
    SYM(init, "retro_init"); SYM(deinit, "retro_deinit"); SYM(set_environment, "retro_set_environment");
    SYM(set_video_refresh, "retro_set_video_refresh"); SYM(set_audio_sample, "retro_set_audio_sample");
    SYM(set_audio_sample_batch, "retro_set_audio_sample_batch"); SYM(set_input_poll, "retro_set_input_poll");
    SYM(set_input_state, "retro_set_input_state"); SYM(get_system_av_info, "retro_get_system_av_info");
    SYM(load_game, "retro_load_game"); SYM(unload_game, "retro_unload_game"); SYM(run, "retro_run");
    SYM(serialize_size, "retro_serialize_size"); SYM(serialize, "retro_serialize"); SYM(unserialize, "retro_unserialize");
    SYM(cheat_set, "retro_cheat_set"); SYM(fulldex_freecam, "fulldex_set_freecam");
#undef SYM
    return core.init && core.run && core.load_game;
}

static void Usage()
{
    Log("FullDex 3DS Emulator\n"
        "  --rom <file>      the game (.3ds, .cci, .cxi, decrypted)\n"
        "  --core <file>     azahar_libretro (default: beside this program)\n"
        "  --data <folder>   where the emulator keeps its files (default: emu3ds beside this program)\n"
        "  --save <file>     FullDex's copy of the player's save, kept the same\n"
        "  --states <folder> --cheats <file> --title <name> --scale <1-10> --layout <single_screen|large_screen|default|side_by_side>\n"
        "  --option key=value  --fullscreen  --mute\n");
}

int main(int argc, char** argv)
{
    std::string corePath;
    // (the command line, then FULLDEX_EMU3DS_TEST's words: tests through FullDex add theirs there)
    std::vector<std::string> words(argv + 1, argv + argc);
    if (const char* t = getenv("FULLDEX_EMU3DS_TEST"))
    {
        std::string w;
        for (const char* q = t;; q++)
        {
            if (*q == ' ' || !*q) { if (!w.empty()) words.push_back(w); w.clear(); if (!*q) break; }
            else w += *q;
        }
    }
    const int n = (int)words.size();
    for (int i = 0; i < n; i++)
    {
        const std::string a = words[i];
        auto next = [&]() { return i + 1 < n ? words[++i] : std::string(); };
        if (a == "--rom") g_rom = next();
        else if (a == "--core") corePath = next();
        else if (a == "--data") g_data = next();
        else if (a == "--save") g_save = next();
        else if (a == "--states") g_states = next();
        else if (a == "--cheats") g_cheats = next();
        else if (a == "--title") g_title = next();
        else if (a == "--scale") g_scale = std::max(1, std::min(10, atoi(next().c_str())));
        else if (a == "--layout") g_layout = next();
        else if (a == "--fullscreen") g_fullscreen = true;
        else if (a == "--shot") g_shot = next();
        else if (a == "--log")
        {
            const std::string p = next();
#ifdef _WIN32
            g_log = _wfopen(fs::u8path(p).wstring().c_str(), L"w"); // (a folder with letters outside ASCII too)
#else
            g_log = fopen(p.c_str(), "w");
#endif
        }
        else if (a == "--shot-at") g_shotAt = atof(next().c_str());
        else if (a == "--quit-at") g_quitAt = atof(next().c_str());
        else if (a == "--shot2") g_shot2 = next();
        else if (a == "--shot2-at") g_shot2At = atof(next().c_str());
        else if (a == "--cams")
        {
            std::string v = next() + ";";
            for (size_t p = 0, c; (c = v.find(';', p)) != std::string::npos; p = c + 1)
            {
                CamTest t {};
                char shot[1024] = "";
                if (sscanf(v.substr(p, c - p).c_str(), "%lf:%f:%f:%f:%f:%f:%f:%1023[^;]", &t.at, &t.yaw, &t.pitch, &t.pivot, &t.pivotY, &t.fov, &t.rot, shot) >= 7)
                {
                    t.shot = shot;
                    g_camTests.push_back(t);
                }
            }
        }
        else if (a == "--cam") { const std::string v = next(); sscanf(v.c_str(), "%f,%f,%lf", &g_camYaw, &g_camPitch, &g_camAt); }
        else if (a == "--press")
        {
            // ("12:A,13:A,20:START": a button at each time)
            std::string v = next() + ",";
            static const std::map<std::string, unsigned> ids = { {"A", RETRO_DEVICE_ID_JOYPAD_A}, {"B", RETRO_DEVICE_ID_JOYPAD_B},
                {"X", RETRO_DEVICE_ID_JOYPAD_X}, {"Y", RETRO_DEVICE_ID_JOYPAD_Y}, {"START", RETRO_DEVICE_ID_JOYPAD_START},
                {"SELECT", RETRO_DEVICE_ID_JOYPAD_SELECT}, {"UP", RETRO_DEVICE_ID_JOYPAD_UP}, {"DOWN", RETRO_DEVICE_ID_JOYPAD_DOWN},
                {"LEFT", RETRO_DEVICE_ID_JOYPAD_LEFT}, {"RIGHT", RETRO_DEVICE_ID_JOYPAD_RIGHT}, {"L", RETRO_DEVICE_ID_JOYPAD_L}, {"R", RETRO_DEVICE_ID_JOYPAD_R} };
            for (size_t p = 0, c; (c = v.find(',', p)) != std::string::npos; p = c + 1)
            {
                const std::string one = v.substr(p, c - p);
                const size_t colon = one.find(':');
                if (colon == std::string::npos) continue;
                const auto it = ids.find(one.substr(colon + 1));
                if (it != ids.end()) g_presses.push_back({ atof(one.c_str()), it->second });
            }
        }
        else if (a == "--mute") g_mute = true;
        else if (a == "--option") { const std::string kv = next(); const size_t eq = kv.find('='); if (eq != std::string::npos) g_force[kv.substr(0, eq)] = kv.substr(eq + 1); }
        else if (a == "--help" || a == "-h") { Usage(); return 0; }
        else if (g_rom.empty()) g_rom = a;
    }
    if (g_rom.empty()) { Usage(); return 2; }
    char* base = SDL_GetBasePath();
    const std::string here = base ? base : "./";
    SDL_free(base);
#ifdef _WIN32
    if (corePath.empty()) corePath = here + "azahar_libretro.dll";
#elif defined(__APPLE__)
    if (corePath.empty()) corePath = here + "azahar_libretro.dylib";
#else
    if (corePath.empty()) corePath = here + "azahar_libretro.so";
#endif
    if (g_data.empty()) g_data = here + "emu3ds";
    std::error_code ec;
    fs::create_directories(fs::u8path(g_data), ec);

    // (FullDex's choices: OpenGL, the JIT, the layout, the resolution, the shader cache, the New 3DS)
    g_force["citra_graphics_api"] = "OpenGL";
    g_force["citra_use_cpu_jit"] = "enabled";
    g_force["citra_layout_option"] = g_layout;
    g_force["citra_resolution_factor"] = std::to_string(g_scale);
    g_force["citra_use_disk_shader_cache"] = "enabled";
    g_force["citra_use_hw_shader"] = "enabled";
    g_force["citra_is_new_3ds"] = "New 3DS";
    g_force["citra_use_libretro_save_path"] = "LibRetro Default";
    g_force["citra_analog_function"] = "c_stick";

    const std::string id = TitleId(g_rom);
    GameSettings(id);
    Log("[emu3ds] %s (%s)\n", g_rom.c_str(), id.empty() ? "no title id" : id.c_str());

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) { Log("[emu3ds] SDL: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    g_win = SDL_CreateWindow(g_title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 768,
                             SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (g_fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    if (!g_win) { Log("[emu3ds] window: %s\n", SDL_GetError()); return 1; }
    g_gl = SDL_GL_CreateContext(g_win);
    if (!g_gl) { Log("[emu3ds] OpenGL 4.3: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetSwapInterval(0); // (paced by the clock below, at 60, whatever the screen's rate)
#define GLP(v, n) v = (decltype(v))SDL_GL_GetProcAddress(n)
    GLP(pGenFramebuffers, "glGenFramebuffers"); GLP(pBindFramebuffer, "glBindFramebuffer");
    GLP(pFramebufferTexture2D, "glFramebufferTexture2D"); GLP(pGenRenderbuffers, "glGenRenderbuffers");
    GLP(pBindRenderbuffer, "glBindRenderbuffer"); GLP(pRenderbufferStorage, "glRenderbufferStorage");
    GLP(pFramebufferRenderbuffer, "glFramebufferRenderbuffer"); GLP(pBlitFramebuffer, "glBlitFramebuffer");
    GLP(pCheckFramebufferStatus, "glCheckFramebufferStatus");
#undef GLP
    Log("[emu3ds] OpenGL %s on %s\n", (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER));

    void* lib = nullptr;
    if (!Load(lib, corePath.c_str())) { Log("[emu3ds] couldn't load the core %s\n", corePath.c_str()); return 1; }
    Log("[emu3ds] core %s%s\n", corePath.c_str(), core.fulldex_freecam ? " (free camera)" : "");

    SyncSave(id, true);

    core.set_environment(Environment);
    core.set_video_refresh(VideoRefresh);
    core.set_audio_sample(AudioSample);
    core.set_audio_sample_batch(AudioBatch);
    core.set_input_poll(InputPoll);
    core.set_input_state(InputState);
    core.init();

    retro_game_info info {};
    info.path = g_rom.c_str();
    if (!core.load_game(&info)) { Log("[emu3ds] the core couldn't load %s\n", g_rom.c_str()); return 3; }
    retro_system_av_info av {};
    core.get_system_av_info(&av);
    g_rate = av.timing.sample_rate > 0 ? (int)av.timing.sample_rate : 32728;
    // (big enough for every layout at this resolution: side by side is 720 wide, top and bottom 480 high)
    MakeFramebuffer(720 * g_scale, 480 * g_scale);
    if (g_hw.context_reset) g_hw.context_reset();

    SDL_AudioSpec want {}, got {};
    want.freq = g_rate; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    g_audio = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
    if (g_audio) SDL_PauseAudioDevice(g_audio, 0);

    LoadCheats();
    for (int i = 0; i < SDL_NumJoysticks() && !g_pad; i++) if (SDL_IsGameController(i)) g_pad = SDL_GameControllerOpen(i);

    const double frame = 1.0 / (av.timing.fps > 0 ? av.timing.fps : 60.0);
    const Uint64 freq = SDL_GetPerformanceFrequency();
    Uint64 next = SDL_GetPerformanceCounter();
    Uint32 lastCam = SDL_GetTicks();
    bool r3Was = false;
    while (!g_quit)
    {
        SDL_Event e;
        while (SDL_PollEvent(&e))
        {
            if (e.type == SDL_QUIT) g_quit = true;
            else if (e.type == SDL_CONTROLLERDEVICEADDED && !g_pad) g_pad = SDL_GameControllerOpen(e.cdevice.which);
            else if (e.type == SDL_KEYDOWN && !e.key.repeat)
            {
                const SDL_Keycode k = e.key.keysym.sym;
                if (k == SDLK_ESCAPE) g_quit = true;
                else if (k == SDLK_F11 || (k == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)))
                    SDL_SetWindowFullscreen(g_win, (SDL_GetWindowFlags(g_win) & SDL_WINDOW_FULLSCREEN_DESKTOP) ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
                else if (k == SDLK_F1)
                {
                    // (the screens: one screen, then the top big with the touch screen beside it, then both)
                    static const char* order[] = { "single_screen", "large_screen", "default", "side_by_side" };
                    int i = 0;
                    while (i < 4 && g_layout != order[i]) i++;
                    g_layout = order[(i + 1) % 4];
                    g_opts["citra_layout_option"] = g_layout;
                    g_optsChanged = true;
                    Log("[emu3ds] layout %s\n", g_layout.c_str());
                }
                else if (k == SDLK_F12) Shot(g_data + "/screenshot.bmp");
                else if (k == SDLK_F2) SaveState(1);
                else if (k == SDLK_F4) LoadState(1);
                else if (k == SDLK_c) { g_camOn = !g_camOn; SendCamera(); Log("[emu3ds] free camera %s\n", g_camOn ? "on" : "off"); }
            }
        }
        g_keys = SDL_GetKeyboardState(nullptr);
        g_fast = Axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000 || Key(SDL_SCANCODE_SPACE);

        // (the free camera: on by the right stick, if this core has it)
        const Uint32 now = SDL_GetTicks();
        const float dt = std::min(0.1f, (now - lastCam) / 1000.0f);
        lastCam = now;
        if (core.fulldex_freecam && g_pad)
        {
            const float rx = Axis(SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f, ry = Axis(SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;
            const bool r3 = Pad(SDL_CONTROLLER_BUTTON_RIGHTSTICK);
            bool moved = false;
            if (fabsf(rx) > 0.2f || fabsf(ry) > 0.2f)
            {
                if (!g_camOn) g_camOn = true;
                g_yaw += (fabsf(rx) > 0.2f ? rx : 0) * 2.0f * dt;
                g_pitch = std::max(-0.6f, std::min(0.9f, g_pitch + (fabsf(ry) > 0.2f ? ry : 0) * 1.2f * dt));
                moved = true;
            }
            if (r3 && !r3Was) { g_yaw = g_pitch = g_dist = 0; moved = true; } // (R3: back where the game puts it)
            r3Was = r3;
            if (moved) SendCamera();
        }

        const int runs = g_fast ? 4 : 1;
        for (int i = 0; i < runs && !g_quit; i++)
        {
            core.run();
        }
        Present();
        static Uint32 beat = SDL_GetTicks();
        static unsigned frames = 0;
        frames++;
        if (SDL_GetTicks() - beat >= 5000) { Log("[emu3ds] %u frames in %.1f s, %dx%d\n", frames, (SDL_GetTicks() - beat) / 1000.0, g_lastW, g_lastH); beat = SDL_GetTicks(); frames = 0; }

        // (paced to the game's rate; fast forward runs four frames a step)
        next += (Uint64)(frame * freq);
        const Uint64 t = SDL_GetPerformanceCounter();
        if (t < next)
        {
            const double wait = (double)(next - t) / freq;
            if (wait > 0.002) SDL_Delay((Uint32)((wait - 0.0015) * 1000));
            while (SDL_GetPerformanceCounter() < next) {}
        }
        else if (t - next > (Uint64)(freq / 10)) next = t; // (fell well behind: start again from now)
    }

    core.unload_game();
    core.deinit();
    SyncSave(id, false);
    if (g_audio) SDL_CloseAudioDevice(g_audio);
    SDL_GL_DeleteContext(g_gl);
    SDL_DestroyWindow(g_win);
    SDL_Quit();
    return 0;
}
