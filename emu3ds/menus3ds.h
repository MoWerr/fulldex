// emu3ds: the in-game menus on the one screen, as FullDex's built 3DS games lay them out (omega-nx's menus.rs, ported):
// parts of the two screens cut out to their own shapes and laid out over the panel, the screen a menu does not need left
// out. Which menu is up comes from the modules the game has loaded (scene3ds.h) and the textures it draws with (the
// core's fulldex_watch). A touch on a piece touches the bottom screen where it came from. Every layout is drawn on a
// 1280 x 720 canvas scaled to the area. Omega Ruby, Alpha Sapphire, X and Y here; the X menu is xmenu3ds.h.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <cstdint>
#include <string>
#include <vector>
#include "menu_gl.h"

namespace Menus3ds {

using MenuGL::Look;
using MenuGL::Piece;

// ---- the textures watched for (menus.rs): each by its hash, at its size where noted there, else at the sizes a small
// picture of the game could be
enum Mark { CHOICES, CHOICES_XY0, CHOICES_XY1, CHOICES_XY2, BRACKETS, CONTEST, MEMO, MOVE_CHECK0, MOVE_CHECK1, PC_TEXT, PARTY_US0, PARTY_US1, MARKS };
struct Watch { uint64_t hash; uint32_t w, h; int mark; };
inline const std::vector<Watch>& Watched()
{
    static std::vector<Watch> v;
    if (!v.empty()) return v;
    v.push_back({ 0x2a491fed85b227ddull, 32, 32, CHOICES });       // the party's choices (32x32 RGBA4)
    v.push_back({ 0x3fb29fdb5e10665bull, 16, 16, CHOICES_XY0 });   // X and Y's party choices (16x16 RGBA8 pieces)
    v.push_back({ 0xb06a1f5a9fc2949bull, 16, 16, CHOICES_XY1 });
    v.push_back({ 0xccb26de9f5f403d7ull, 16, 16, CHOICES_XY2 });
    v.push_back({ 0xdd78e61b2d267d31ull, 32, 32, BRACKETS });      // the cursor's corner brackets (32x32 RGBA4)
    static const uint32_t sizes[8][2] = { { 16, 16 }, { 32, 16 }, { 32, 32 }, { 64, 32 }, { 64, 64 }, { 128, 32 }, { 128, 64 }, { 256, 64 } };
    const std::pair<uint64_t, int> unsized[5] = { { 0x1b4e72a9e79b5acbull, CONTEST }, { 0xf65090b44a98c6b4ull, MEMO }, { 0x46b4cc30bc8a3d50ull, MOVE_CHECK0 },
                                                   { 0x5771d2ab181ec502ull, MOVE_CHECK1 }, { 0xceca8ad672151900ull, PC_TEXT } };
    for (const auto& u : unsized) for (const auto& s : sizes) v.push_back({ u.first, s[0], s[1], u.second });
    // Ultra Sun and Moon's party, which loads no module the scene knows: its big list pictures say it is up
    static const uint32_t big[10][2] = { { 64, 64 }, { 128, 64 }, { 128, 128 }, { 256, 64 }, { 256, 128 }, { 256, 256 }, { 512, 256 }, { 256, 512 }, { 512, 512 }, { 128, 256 } };
    for (const auto& s : big) { v.push_back({ 0x3cd12611ed2d4db5ull, s[0], s[1], PARTY_US0 }); v.push_back({ 0xec2913f6463273bcull, s[0], s[1], PARTY_US1 }); }
    return v;
}

enum Screen { NONE, PARTY, CHOICES_UP, SUMMARY, SUMMARY_CONTEST, SUMMARY_MEMO, SUMMARY_MOVES, OPTIONS, SAVE, BOXES, PC_MENU, PC_TEXT_UP, BAG,
              US_PASSPORT, US_TOWNMAP, US_VIDEO, US_SUMMARY, US_DEX, US_BOX, US_OPTIONS, US_BAG, US_PARTY, US_PELAGO };
inline const char* Name(Screen s)
{
    static const char* n[] = { "none", "party", "party's choices", "summary", "summary (contest)", "summary (memo)", "summary (a move)", "options", "save", "boxes",
                               "PC's choices", "PC talking", "bag", "Trainer Passport", "Town Map", "Battle Video", "summary", "Pokedex", "PC boxes", "options", "bag",
                               "party", "Poke Pelago" };
    return n[s];
}

// what is up now: from the modules loaded and the marks seen lately (recent: a mark drawn with in the last few frames)
template <class Has, class Recent> inline Screen Pick(Has has, Recent recent, bool xy)
{
    if (has("DllStatus"))
        return recent(MOVE_CHECK0) || recent(MOVE_CHECK1) ? SUMMARY_MOVES : recent(MEMO) ? SUMMARY_MEMO : recent(CONTEST) ? SUMMARY_CONTEST : SUMMARY;
    if (xy && has("DllTownmap")) return NONE; // (X and Y's Fly map over the party: as it is)
    if (has("DllPokeList")) return recent(CHOICES) || (xy && recent(CHOICES_XY0)) ? CHOICES_UP : PARTY;
    if (has("DllConfig")) return OPTIONS;
    if (has("DllBox")) return BOXES;
    if (has("DllPCMenu")) return recent(PC_TEXT) ? PC_TEXT_UP : PC_MENU;
    if (has("DllBag")) return BAG;
    if (has("DllReport")) return SAVE;
    return NONE;
}

// Ultra Sun and Moon's, from their modules (and the party from its pictures), as menus.rs tells them
template <class Has, class Recent> inline Screen PickUs(Has has, Recent recent)
{
    if (has("Zukan")) return US_DEX;
    if (has("TownMap")) return US_TOWNMAP;
    if (has("Status") || has("StatusUpper")) return US_SUMMARY;
    if (has("Box")) return US_BOX;
    if (has("Config")) return US_OPTIONS;
    if (has("Bag")) return US_BAG;
    if (has("TrainerPass")) return US_PASSPORT;
    if (has("Resort")) return US_PELAGO;
    if (has("BattleVideoPlayer")) return US_VIDEO;
    if (recent(PARTY_US0) && recent(PARTY_US1)) return US_PARTY;
    return NONE;
}

// an area of the window that touches the bottom screen: at a point, or, with a region, where the touch falls in that
// part of the bottom screen
struct Button { int area[4]; float at[2]; bool region = false; float r[4] = {}; };

constexpr bool TOP = true, BOTTOM = false;

struct Canvas
{
    float k, ox, oy;
    std::vector<Piece> pieces;
    std::vector<Button> buttons;
    Canvas(const float area[4])
    {
        k = std::min(area[2] / 1280.0f, area[3] / 720.0f);
        ox = std::round(area[0] + std::max(0.0f, (area[2] - 1280 * k) / 2));
        oy = std::round(area[1] + std::max(0.0f, (area[3] - 720 * k) / 2));
    }
    void Rect(const float to[4], int out[4]) const
    {
        const int x = (int)std::lround(ox + to[0] * k), y = (int)std::lround(oy + to[1] * k);
        out[0] = x; out[1] = y;
        out[2] = (int)std::lround(ox + (to[0] + to[2]) * k) - x;
        out[3] = (int)std::lround(oy + (to[1] + to[3]) * k) - y;
    }
    // part of a screen into a rectangle, with a look (its radius in canvas units)
    void Put(bool top, const float from[4], const float to[4], Look look = Look())
    {
        Piece p; p.top = top;
        std::copy(from, from + 4, p.from);
        Rect(to, p.to);
        look.radius *= k;
        p.look = look;
        pieces.push_back(p);
    }
    void Put(bool top, std::initializer_list<float> from, std::initializer_list<float> to, Look look = Look())
    {
        float a[4], b[4]; std::copy(from.begin(), from.end(), a); std::copy(to.begin(), to.end(), b); Put(top, a, b, look);
    }
    // a plain colour, rounded
    void Fill(const float to[4], int r, int g, int b, float radius)
    {
        Look l; l.radius = radius; l.fill[0] = r / 255.0f; l.fill[1] = g / 255.0f; l.fill[2] = b / 255.0f; l.fill[3] = 1;
        const float from[4] = { 0, 0, 1, 1 };
        Put(TOP, from, to, l);
    }
    // part of the bottom screen into a rectangle that touches the bottom screen at its middle
    void Btn(const float from[4], const float to[4], Look look = Look())
    {
        Put(BOTTOM, from, to, look);
        Button b; Rect(to, b.area); b.at[0] = from[0] + from[2] / 2; b.at[1] = from[1] + from[3] / 2;
        buttons.push_back(b);
    }
    // a rectangle that touches the bottom screen where the touch falls in a part of it
    void Region(const float to[4], const float r[4])
    {
        Button b; Rect(to, b.area); b.region = true; std::copy(r, r + 4, b.r);
        buttons.push_back(b);
    }
    // the game's red cursor brackets round a place, kept alone (only what is near their red), at the same scale as a
    // piece put there: shows them wherever the game has its cursor, without measuring where
    void Brackets(const float from[4], const float to[4])
    {
        const float sx = to[2] / from[2], sy = to[3] / from[3];
        const float x0 = std::max(0.0f, from[0]), y0 = std::max(0.0f, from[1]);
        const float x1 = std::min(320.0f, from[0] + from[2]), y1 = std::min(240.0f, from[1] + from[3]);
        const float t[4] = { to[0] + (x0 - from[0]) * sx, to[1] + (y0 - from[1]) * sy, (x1 - x0) * sx, (y1 - y0) * sy };
        const float f[4] = { x0, y0, x1 - x0, y1 - y0 };
        Look l; l.key[0] = 0.86f; l.key[1] = 0.1f; l.key[2] = 0.1f; l.key[3] = -0.28f;
        Put(BOTTOM, f, t, l);
    }
};

inline Look Round(float r) { Look l; l.radius = r; return l; }
inline Look Keyed(float r, float g, float b, float within) { Look l; l.key[0] = r; l.key[1] = g; l.key[2] = b; l.key[3] = within; return l; }

// the world over the whole canvas: the top screen less the rows a 16:9 panel has no room for, at its own shape
inline void World(Canvas& c, float rows)
{
    const float wide = rows * 400 / 240;
    c.Put(TOP, { (400 - wide) / 2, 0, wide, rows }, { 0, 0, 1280, 720 });
}

// ---- the party: the six slots three across and two down, the chosen one with the game's red corners, the Switch and
// Item buttons and the back arrow in the lower right corner, no X (James chose C, rounded). Every slot keeps its size
// here (the built games raise the chosen one where they can measure the cursor's draws).
constexpr float PARTY_SLOTS[6][4] = { { 0, 5, 160, 66 }, { 163, 20, 155, 55 }, { 2, 74, 156, 57 }, { 163, 83, 155, 56 }, { 2, 138, 156, 57 }, { 163, 147, 155, 56 } };
inline void Party(Canvas& c)
{
    c.Put(BOTTOM, { 300, 120, 1, 1 }, { 0, 0, 1280, 720 });
    const float s = 2.4f, cw = 384, ch = 158, x0 = (1280 - (3 * cw + 2 * 16)) / 2;
    for (int i = 0; i < 6; i++)
    {
        const float* slot = PARTY_SLOTS[i];
        const float column = (float)(i % 3), row = (float)(i / 3);
        const float w = slot[2] * s, h = slot[3] * s;
        const float x = x0 + column * (cw + 16) + (cw - w) / 2, y = 120 + row * (ch + 20) + (ch - h) / 2;
        const float to[4] = { x, y, w, h };
        c.Btn(slot, to, Round(16));
        const float inx = 6, iny = 5;
        const float bf[4] = { slot[0] - inx, slot[1] - iny, slot[2] + 2 * inx, slot[3] + 2 * iny };
        const float bt[4] = { x - inx * s, y - iny * s, w + 2 * inx * s, h + 2 * iny * s };
        c.Brackets(bf, bt);
    }
    const float back[4] = { 282.5f, 211, 25.5f, 27 };
    const float pills[2][4] = { { 12.5f, 212.5f, 56, 25.5f }, { 82.5f, 212.5f, 55, 25.5f } };
    const float bs = 2.4f, bw = back[2] * bs, bh = back[3] * bs, bx = 1280 - 28 - bw, by = 720 - 28 - bh;
    const float bto[4] = { bx, by, bw, bh };
    c.Btn(back, bto, Round(std::min(bw, bh) / 2));
    float x = bx - 24;
    for (int i = 1; i >= 0; i--)
    {
        const float w = pills[i][2] * bs, h = pills[i][3] * bs;
        x -= w;
        const float to[4] = { x, by + (bh - h) / 2, w, h };
        c.Btn(pills[i], to, Round(h / 2));
        x -= 16;
    }
}

// ---- the party's choices: the party's green, the question at the bottom left like a text box and the choices in a
// column in the lower right (James chose 2). The game sizes the buttons to their longest word and stacks them up from
// the bottom: here as the built games take them when they cannot measure them (220 and six), the column's left edge
// read from the bottom screen where it can be (left, rows).
inline void Choices(Canvas& c, float left, int rows)
{
    const float all[4] = { 0, 0, 1280, 720 };
    c.Fill(all, 32, 73, 41, 0);
    const float s = 2.2f, h = 28 * s, pitch = 30 * s, bottom = 720 - 22, top = bottom - (5 * pitch + h);
    const float w = (319 - left) * s;
    for (int i = 6 - rows; i < 6; i++)
    {
        const float from[4] = { left, 61 + 30.0f * i, 319 - left, 28 };
        const float to[4] = { 1280 - 22 - w, top + pitch * i, w, h };
        c.Btn(from, to, Round(4.5f * s));
        const float bf[4] = { from[0] - 3, from[1] - 3, from[2] + 6, from[3] + 6 };
        const float bt[4] = { to[0] - 3 * s, to[1] - 3 * s, to[2] + 6 * s, to[3] + 6 * s };
        c.Brackets(bf, bt);
    }
    const float qs = 2.0f;
    const float q[4] = { 22, bottom - 55 * qs, 317 * qs, 55 * qs };
    c.Fill(q, 221, 80, 70, 7 * qs);
    const float qi[4] = { q[0] + 3 * qs, q[1] + 3 * qs, q[2] - 6 * qs, q[3] - 6 * qs };
    c.Fill(qi, 89, 134, 130, 5 * qs);
    // the question's words, white, kept alone over the solid box
    const float words[4] = { 8, 6, 300, 48 };
    const float wto[4] = { q[0] + 6 * qs, q[1] + 3 * qs, words[2] * qs, words[3] * qs };
    c.Put(BOTTOM, words, wto, Keyed(1, 1, 1, -0.35f));
}

// ---- a Pokemon's summary: the top screen's panels flush left, the Pokemon on the right, the four moves two by two
// under the panels, the round buttons under the Pokemon (James chose B); on the memo page the memo bigger, and checking
// a move, back alone and the order hint under the moves
inline void Summary(Canvas& c, Screen page)
{
    c.Put(TOP, { 399, 8, 1, 150 }, { 0, 0, 1280, 720 });
    const bool contest = page == SUMMARY_CONTEST, memo = page == SUMMARY_MEMO, moves = page == SUMMARY_MOVES;
    const Look key = contest ? Keyed(0.95f, 0.56f, 0.58f, 0.1f) : memo ? Keyed(0.94f, 0.74f, 0.25f, 0.12f) : Keyed(0.53f, 0.62f, 0.91f, 0.1f);
    if (memo)
    {
        c.Put(TOP, { 0, 0, 400, 8 }, { 0, 0, 800, 16 });
        const float m[4] = { 52, 13, 296, 200 };
        const float s = std::min(820 / m[2], 640 / m[3]), w = m[2] * s, h = m[3] * s;
        const float to[4] = { (857 - w) / 2, (720 - h) / 2, w, h };
        c.Put(TOP, m, to, key);
    }
    else
    {
        c.Put(TOP, { 0, 8, 400, 232 }, { 0, 16, 800, 464 }, key);
        for (int i = 0; i < 4; i++)
        {
            const float from[4] = { 140, 10 + 50.0f * i, 176, 40 };
            const float to[4] = { 16 + (i % 2) * 368.0f, 484 + (i / 2) * 92.0f, 352, 80 };
            c.Btn(from, to, Round(10));
        }
    }
    c.Put(BOTTOM, { 0, 0, 137, 210 }, { 873, 20, 391, 600 }, Round(23));
    const float icons[5][3] = { { 21, 225, 14.5f }, { 54.5f, 224.5f, 12.5f }, { 90.5f, 224.5f, 12.5f }, { 255, 225, 13 }, { 295, 225, 13 } };
    const float s = 1.9f;
    float total = (3 * 10 + 24) * s;
    for (const auto& ic : icons) total += 2 * ic[2] * s;
    float x = 873 + (391 - total) / 2;
    for (int i = 0; i < 5; i++)
    {
        const float d = 2 * icons[i][2] * s;
        if (!moves || i == 4)
        {
            const float from[4] = { icons[i][0] - icons[i][2], icons[i][1] - icons[i][2], 2 * icons[i][2], 2 * icons[i][2] };
            const float to[4] = { x, 660 - d / 2, d, d };
            c.Btn(from, to, Round(d / 2));
        }
        x += d + (i == 2 ? 24 : 10) * s;
    }
    if (moves)
    {
        const float bar[4] = { 2, 213, 276, 24 };
        const float w = bar[2] * 2, h = bar[3] * 2;
        const float to[4] = { 16 + (720 + 16 - w) / 2, 664, w, h };
        c.Put(BOTTOM, bar, to, Round(20));
    }
}

// a screen part stretched wider by repeating one column at x in each band (y0, y1, x) (menus.rs dragged)
inline void Dragged(Canvas& c, bool top, const float from[4], const std::vector<std::array<float, 3>>& bands, const float to[4])
{
    const float s = to[3] / from[3], extra = to[2] / s - from[2];
    for (const auto& b : bands)
    {
        const float y = to[1] + (b[0] - from[1]) * s, h = (b[1] - b[0]) * s, x = b[2];
        c.Put(top, { from[0], b[0], x - from[0], b[1] - b[0] }, { to[0], y, (x - from[0]) * s, h });
        c.Put(top, { x, b[0], 1, b[1] - b[0] }, { to[0] + (x - from[0]) * s, y, extra * s, h });
        c.Put(top, { x, b[0], from[0] + from[2] - x, b[1] - b[0] }, { to[0] + (x - from[0] + extra) * s, y, (from[0] + from[2] - x) * s, h });
    }
}

// ---- the options: the list dragged wide across the top (rows longer between the name and the arrows), the help box
// along the bottom
inline void Options(Canvas& c)
{
    const float s = 2.4f;
    const float b[4] = { 0, 0, 320, 240 }, bto[4] = { 0, 0, 1280, 240 * s };
    Dragged(c, BOTTOM, b, { { 0, 206, 150 }, { 206, 240, 86 } }, bto);
    const float t[4] = { 0, 178, 400, 62 }, tto[4] = { 0, 720 - 62 * s, 1280, 62 * s };
    Dragged(c, TOP, t, { { 178, 240, 385 } }, tto);
    const float extra = 1280 / s - 320;
    auto push = [&](float tx0, float tx1, float y, float hh, float ax, float ay)
    {
        const float to[4] = { tx0, y, tx1 - tx0, hh };
        Button bt; c.Rect(to, bt.area); bt.at[0] = ax; bt.at[1] = ay; c.buttons.push_back(bt);
    };
    for (int i = 0; i < 5; i++)
    {
        const float y = 42 + 30.0f * i;
        push(0, 150 * s, y * s, 28 * s, 75, y + 14);
        push((150 + extra) * s, (320 + extra) * s, y * s, 28 * s, 235, y + 14);
    }
    // the buttons bar: X on the left, CONFIRM and QUIT moved right
    const float bar[3][2] = { { 48, 26 }, { 103, 105 }, { 212, 105 } };
    for (const auto& bb : bar)
    {
        const float x = bb[0] < 86 ? bb[0] * s : (bb[0] + extra) * s;
        push(x, x + bb[1] * s, 210 * s, 28 * s, bb[0] + bb[1] / 2, 224);
    }
}

// ---- saving: the world over the whole canvas, the save panel on it on the right, rounded (James chose it)
inline void Save(Canvas& c)
{
    World(c, 240);
    const float s = 1280.0f / 720, w = 320 * s, h = 240 * s;
    const float to[4] = { 1280 - w - 12, (720 - h) / 2, w, h };
    const float all[4] = { 0, 0, 320, 240 };
    c.Put(BOTTOM, all, to, Round(12));
    c.Region(to, all);
}

// ---- the boxes: side by side, the bars above and below filled with each screen's own colours (James chose A)
inline void Boxes(Canvas& c, bool xy)
{
    const float s = 1280.0f / 720, tw = 400 * s, h = 240 * s, y = (720 - h) / 2;
    c.Put(TOP, { 395, 1, 1, 1 }, { 0, 0, tw, y + 1 });
    c.Put(TOP, { 200, 239, 1, 1 }, { 0, y + h - 1, tw, 720 - y - h + 1 });
    c.Put(BOTTOM, { 160, 239, 1, 1 }, { tw, 0, 1280 - tw, 720 });
    if (xy)
    {
        // X and Y: the bar above the box in the box's own colours, split where they meet under the buttons
        const float sb = (1280 - tw) / 320, split = 207 * sb;
        c.Put(BOTTOM, { 75, 6, 1, 1 }, { tw, 0, split, y + 1 });
        c.Put(BOTTOM, { 300, 6, 1, 1 }, { tw + split, 0, 1280 - tw - split, y + 1 });
    }
    c.Put(TOP, { 0, 0, 400, 240 }, { 0, y, tw, h });
    const float to[4] = { tw, y, 1280 - tw, h }, all[4] = { 0, 0, 320, 240 };
    c.Put(BOTTOM, all, to);
    c.Region(to, all);
}

// ---- the PC's choices: its plain background over the canvas, the question at the bottom left, the choices in a column
// at the bottom right (their pale green round them left out)
inline void PcMenu(Canvas& c, bool choices)
{
    c.Put(TOP, { 0, 0, 390, 120 }, { 0, 0, 1280, 720 });
    const float s = 1.65f;
    const float q[4] = { 2, 184, 396, 53 };
    const float qto[4] = { 16, 720 - q[3] * s - 16, q[2] * s, q[3] * s };
    c.Put(TOP, q, qto, Round(8 * s));
    if (choices)
    {
        const float list[4] = { 14, 20, 292, 202 };
        const float w = list[2] * s, h = list[3] * s;
        const float to[4] = { 1280 - 16 - w, 720 - 16 - h, w, h };
        c.Put(BOTTOM, list, to, Keyed(0.65f, 0.8f, 0.72f, 0.12f));
        c.Region(to, list);
    }
}

// ---- the bag: the top screen's flap and box stretched across the canvas (more zipper teeth), the description made
// longer through its words, the touch screen at the bottom right with its list's rows made longer, a seam of green
// round it. choicesUp: X and Y with an item's choices up (USE, GIVE, ...), the panel made longer at its left edge
inline void Bag(Canvas& c, bool choicesUp)
{
    const float s = 1.69f, wide = std::round((1280 - 20) / s), n = wide - 400;
    c.Put(TOP, { 120, 200, 210, 40 }, { 0, 0, 1280, 720 });
    c.Put(TOP, { 0, 0, 310, 240 }, { 0, 0, 310 * s, 240 * s });
    for (float x = 310; x < 310 + n; x += 10)
    {
        const float w = std::min(310 + n - x, 10.0f);
        c.Put(TOP, { 310, 0, w, 240 }, { x * s, 0, w * s, 240 * s });
    }
    c.Put(TOP, { 310, 0, 90, 180 }, { (310 + n) * s, 0, 90 * s, 180 * s });
    c.Put(TOP, { 310, 180, 40, 60 }, { (310 + n) * s, 180 * s, 40 * s, 60 * s });
    c.Put(TOP, { 340, 180, 1, 60 }, { (350 + n) * s, 180 * s, 50 * s, 60 * s });
    // the banner and the item's name back in the middle of the flap
    c.Put(TOP, { 310, 0, 1, 97 }, { 96 * s, 0, 208 * s, 97 * s });
    c.Put(TOP, { 96, 0, 208, 97 }, { (wide - 208) / 2 * s, 0, 208 * s, 97 * s });
    // the description: its inside laid again from a plain column at its right end, the words put back whole, the box's
    // blue left out
    const float words[4] = { 48.6f, 106, 308.4f, 54 };
    c.Put(TOP, { 356.5f, words[1], 1, words[3] }, { words[0] * s, words[1] * s, (words[2] + 1.5f + n) * s, words[3] * s });
    const float wto[4] = { words[0] * s, words[1] * s, words[2] * s, words[3] * s };
    c.Put(TOP, words, wto, Keyed(0.565f, 0.89f, 0.953f, 0.1f));
    // the touch screen at the bottom right, rounded, a seam of green round it
    const float m = wide - 320, bw = wide * s, bh = 240 * s, bx = 1280 - bw, by = 720 - bh;
    const float seam[4] = { bx - 6, by - 6, bw + 6, bh + 6 };
    c.Fill(seam, 155, 218, 106, 14);
    const float bands[2][3] = { { choicesUp ? 0.0f : 0.0f, choicesUp ? 52.0f : 209.0f, choicesUp ? 286.0f : 286.0f },
                                { choicesUp ? 52.0f : 209.0f, 240, choicesUp ? 8.0f : 238.0f } };
    for (const auto& b : bands)
    {
        const float y0 = b[0], y1 = b[1], at = b[2], y = by + y0 * s, h = (y1 - y0) * s;
        const float f1[4] = { 0, y0, at, y1 - y0 }, t1[4] = { bx, y, at * s, h };
        const float f2[4] = { at, y0, 1, y1 - y0 }, t2[4] = { bx + at * s, y, m * s, h };
        const float f3[4] = { at, y0, 320 - at, y1 - y0 }, t3[4] = { bx + (at + m) * s, y, (320 - at) * s, h };
        c.Put(BOTTOM, f1, t1); c.Put(BOTTOM, f2, t2); c.Put(BOTTOM, f3, t3);
        const float r2[4] = { at - 1, y0, 1, y1 - y0 };
        c.Region(t1, f1); c.Region(t2, r2); c.Region(t3, f3);
    }
}

// the party's choices as the game draws them this time, read from the bottom screen (320 x 240 RGB, the top row first):
// their left edge, the dark outline of the last (BACK) button along its middle (the picture 1.5 left of the button, as
// the built games measure it), and how many there are, counted up from the bottom while a button's dark lower edge is
// there just inside its left end (the party behind them is lighter). False: not read, kept as it was.
inline bool MeasureChoices(const uint8_t* px, float& left, int& rows)
{
    if (!px) return false;
    auto luma = [&](int x, int y) { const uint8_t* q = px + ((size_t)y * 320 + x) * 3; return (q[0] * 299 + q[1] * 587 + q[2] * 114) / 1000; };
    int l = -1;
    for (int x = 150; x < 300; x++) if (luma(x, 225) < 60) { l = x; break; }
    if (l < 0 || l + 5 >= 320) return false;
    int n = 0;
    for (int i = 5; i >= 0; i--)
    {
        int lo = 255;
        // (stopping above the next one's cursor brackets, 3 over it)
        for (int y = 61 + 30 * i + 16; y <= 61 + 30 * i + 25; y++) lo = std::min(lo, luma(l + 5, y));
        if (lo < 125) n++; else break;
    }
    if (n < 1) return false;
    left = (float)l + 1.5f; rows = n;
    return true;
}

// ---- Ultra Sun and Moon
// a part of the bottom screen into a rectangle, touched where it falls in that part
inline void Part(Canvas& c, const float from[4], const float to[4], float radius)
{
    c.Put(BOTTOM, from, to, Round(radius));
    c.Region(to, from);
}
inline void Part(Canvas& c, std::initializer_list<float> from, std::initializer_list<float> to, float radius)
{
    float a[4], b[4]; std::copy(from.begin(), from.end(), a); std::copy(to.begin(), to.end(), b); Part(c, a, b, radius);
}
// a framed panel's rim and the shadow under it, drawn before the panel itself
inline void Rim(Canvas& c, const float r[4], float radius)
{
    const float sh[4] = { r[0] + 4, r[1] + 6, r[2] + 2, r[3] + 2 }, rim[4] = { r[0] - 4, r[1] - 4, r[2] + 8, r[3] + 8 };
    c.Fill(sh, 8, 24, 64, radius + 2);
    c.Fill(rim, 232, 244, 250, radius + 4);
}
// both screens whole at one scale (1.7), framed and lined up over a backdrop from the game's own screen: the Trainer
// Passport (0), the Town Map and Fly (1), the Battle Video (2), the Summary (3), the Pokedex (4) (James approved them)
inline void PairUs(Canvas& c, int which)
{
    switch (which)
    {
    case 0: c.Put(TOP, { 0, 214, 400, 26 }, { 0, 0, 1280, 720 }); break;
    case 1: c.Put(BOTTOM, { 250, 60, 60, 120 }, { 0, 0, 1280, 720 }); break;
    case 3: c.Put(TOP, { 330, 0, 70, 12 }, { 0, 0, 1280, 720 }); break;
    case 4: c.Put(TOP, { 0, 120, 8, 120 }, { 0, 0, 1280, 720 }); break;
    default: c.Put(BOTTOM, { 0, 140, 320, 60 }, { 0, 0, 1280, 720 }); break;
    }
    const float s = 1.7f, tw = 400 * s, th = 240 * s, bw = 320 * s, g = (1280 - tw - bw) / 3, y = (720 - th) / 2;
    const float top[4] = { g, y, tw, th };
    Rim(c, top, 14);
    const float allTop[4] = { 0, 0, 400, 240 };
    c.Put(TOP, allTop, top, Round(14));
    const float bottom[4] = { 2 * g + tw, y, bw, th };
    Rim(c, bottom, 14);
    const float all[4] = { 0, 0, 320, 240 };
    Part(c, all, bottom, 14);
}
// the PC boxes: the bottom screen (box and party) the panel's height on the right, the top screen's table and its model
// with the moves in a column on the left, over the top screen's pale backdrop
inline void BoxUs(Canvas& c)
{
    c.Put(TOP, { 392, 0, 8, 2 }, { 0, 0, 320, 720 });
    Look r8 = Round(8), r10 = Round(10);
    c.Put(TOP, { 0, 0, 247, 240 }, { 3, 8, 314, 305 }, r8);
    c.Put(TOP, { 247, 0, 153, 240 }, { 34, 318, 252, 396 }, r10);
    const float to[4] = { 320, 0, 960, 720 }, all[4] = { 0, 0, 320, 240 };
    c.Put(BOTTOM, all, to);
    c.Region(to, all);
}
// the options: the water backdrop over the panel, the list big in the middle, the description under it, back and
// Confirm in the corners (James approved it)
inline void OptionsUs(Canvas& c)
{
    c.Put(TOP, { 0, 2, 400, 185 }, { 0, 0, 1280, 720 });
    Part(c, { 0, 3, 320, 162 }, { 213, 24, 853, 432 }, 16);
    c.Put(TOP, { 0, 198, 400, 41 }, { 142, 472, 995, 102 }, Round(12));
    Part(c, { 0, 212, 40, 28 }, { 24, 640, 92, 65 }, 10);
    Part(c, { 229, 212, 91, 28 }, { 1045, 640, 211, 65 }, 10);
}
// the bag (way 1, as the built games have it): the top screen at 1.5 in the corner, the whole touch screen at twice its
// size in the lower right, over the bag's dark green
inline void BagUs(Canvas& c)
{
    const float all[4] = { 0, 0, 1280, 720 };
    c.Fill(all, 28, 44, 40, 0);
    c.Put(TOP, { 0, 0, 400, 240 }, { 12, 12, 400 * 1.5f, 240 * 1.5f }, Round(12));
    Part(c, { 0, 0, 320, 240 }, { 1280 - 640 - 12, 720 - 480 - 12, 640, 480 }, 12);
}
// the party: the top screen's green over the whole panel, the bottom screen flush to the right and bottom at the
// panel's height, a dark band and a white line along its left edge (James: style B)
inline void PartyUs(Canvas& c)
{
    c.Put(TOP, { 0, 0, 400, 240 }, { 0, 0, 1280, 720 });
    const int band[5][3] = { { 160, 215, 85 }, { 135, 190, 75 }, { 105, 160, 62 }, { 75, 130, 50 }, { 50, 100, 42 } };
    for (int i = 0; i < 5; i++) { const float r[4] = { 320 - 7.0f * (5 - i), 0, 7, 720 }; c.Fill(r, band[i][0], band[i][1], band[i][2], 0); }
    const float to[4] = { 320, 0, 960, 720 }, all[4] = { 0, 0, 320, 240 };
    c.Put(BOTTOM, all, to);
    c.Region(to, all);
    const float line[4] = { 318, 0, 3, 720 };
    c.Fill(line, 255, 255, 255, 0);
}
// Poke Pelago: the map filling the panel's height on the right, the band left of it its own left edge stretched, the
// island scene cut out top left (James chose it)
inline void PelagoUs(Canvas& c)
{
    c.Put(BOTTOM, { 0, 0, 3, 240 }, { 0, 0, 320, 720 });
    Part(c, { 0, 0, 320, 240 }, { 320, 0, 960, 720 }, 0);
    c.Put(TOP, { 0, 0, 400, 240 }, { 16, 16, 512, 288 }, Round(16));
}

// the pieces and buttons of a screen over the area (x, y, w, h in window pixels)
inline void Layout(Screen sc, const float area[4], bool xy, bool xyChoices, float choiceLeft, int choiceRows, std::vector<Piece>& pieces, std::vector<Button>& buttons)
{
    Canvas c(area);
    switch (sc)
    {
    case PARTY: Party(c); break;
    case CHOICES_UP: Choices(c, choiceLeft, choiceRows); break;
    case SUMMARY: case SUMMARY_CONTEST: case SUMMARY_MEMO: case SUMMARY_MOVES: Summary(c, sc); break;
    case OPTIONS: Options(c); break;
    case SAVE: Save(c); break;
    case BOXES: Boxes(c, xy); break;
    case PC_MENU: PcMenu(c, true); break;
    case PC_TEXT_UP: PcMenu(c, false); break;
    case BAG: Bag(c, xyChoices); break;
    case US_PASSPORT: PairUs(c, 0); break;
    case US_TOWNMAP: PairUs(c, 1); break;
    case US_VIDEO: PairUs(c, 2); break;
    case US_SUMMARY: PairUs(c, 3); break;
    case US_DEX: PairUs(c, 4); break;
    case US_BOX: BoxUs(c); break;
    case US_OPTIONS: OptionsUs(c); break;
    case US_BAG: BagUs(c); break;
    case US_PARTY: PartyUs(c); break;
    case US_PELAGO: PelagoUs(c); break;
    default: break;
    }
    pieces = std::move(c.pieces);
    buttons = std::move(c.buttons);
}

// where a tap at (x, y) of the window touches the bottom screen (false: on no button)
inline bool Touched(const std::vector<Button>& buttons, float x, float y, float& bx, float& by)
{
    for (const Button& b : buttons)
        if (x >= b.area[0] && y >= b.area[1] && x < b.area[0] + b.area[2] && y < b.area[1] + b.area[3])
        {
            if (b.region) { bx = b.r[0] + (x - b.area[0]) / b.area[2] * b.r[2]; by = b.r[1] + (y - b.area[1]) / b.area[3] * b.r[3]; }
            else { bx = b.at[0]; by = b.at[1]; }
            return true;
        }
    return false;
}

} // namespace Menus3ds
