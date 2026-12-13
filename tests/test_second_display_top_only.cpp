// ROM-free regression for #340: a dual-screen handheld with the bottom screen on its second display
// (DUAL SCREEN WIDE) and the merged widescreen view on its own screen. Menus that the merged view lays out
// with both screens (Black 2's Bag and Summary, a screen shown alone, a corner panel) show only the
// top screen there. Build with C++17 and SDL2 headers.
#include "merged.h"
#include "android_second_screen.h"
#include <cassert>
#include <cstring>
#include <iostream>

static void CheckTopOnly(const Scene& sc)
{
    assert(sc.items.size() == 1);
    const Element& e = sc.items[0];
    assert(e.screen == 0 && e.sx == 0 && e.sy == 0 && e.sw == 256 && e.sh == 192);
    assert(e.dx == 0 && e.dy == 0 && e.scale == 1.0f && e.holeCount == 0 && !e.wideOnly);
    assert(sc.bgScreen < 1);
    for (int s = 0; s < 2; s++) assert(sc.redrawSkip[s] == -1 && sc.redrawUnscroll[s] == -1 && sc.extraRows[s] == 0);
}

int main()
{
    using namespace DsDisplayState;
    // Which second-display states put the bottom screen there while this screen keeps its layout.
    assert(!BottomShown(0));
    assert(!BottomShown(1ULL << 28));                  // DUAL SCREEN WIDE before its first frame is shown
    assert(BottomShown((1ULL << 28) | Ready));
    assert(BottomShown((1ULL << 28) | Ready | AcceptingFrames | (1ULL << 24)));
    assert(!BottomShown(Ready));                       // OFF
    assert(!BottomShown((2ULL << 28) | Ready));        // DS SPLIT: the layout is Top already (Physical)
    assert(!BottomShown((3ULL << 28) | Ready));        // DS SWAPPED
    assert(!BottomShown((4ULL << 28) | Ready));        // COMPANION: the bottom screen stays here
    for (int mode = 0; mode < 8; mode++)
        assert(!(BottomShown(((uint64_t)mode << 28) | Ready) && Physical(((uint64_t)mode << 28) | Ready)));

    constexpr uint32_t topColour = 0xFFC02020, bottomColour = 0xFF00C000;
    std::vector<uint32_t> top(256 * 192, topColour), bottom(256 * 192, bottomColour);
    ScreenImage screens[2] = { { top.data(), nullptr }, { bottom.data(), nullptr } };
    ScreenImage all[8] = { screens[0], screens[1], { bottom.data(), nullptr }, { bottom.data(), nullptr },
                           { bottom.data(), nullptr }, { bottom.data(), nullptr }, { bottom.data(), nullptr }, { bottom.data(), nullptr } };
    int changedScenes = 0;
    for (int width : { 1024, 1280, 1920, 2560 })
    {
        const MergedView view = MergedMakeView(width, 768);
        std::vector<Scene> menus;
        menus.push_back(BagScene(view.width, screens));
        menus.push_back(Stack("summary", { Crop(0, 0, 0, 256, 192), Crop(1, 0, 0, 256, 192) }, true, view.width));
        menus.push_back(Stack("spread", { Crop(0, 0, 0, 256, 192), Crop(1, 0, 0, 256, 192) }, true, view.width));
        menus.push_back(SideBySide("pokedex-page", Crop(1, 0, 0, 256, 192), FullScreen(0), view.width));
        menus.push_back(TouchLargeScene(view.width, "touch-large"));
        {
            Scene bottomAlone; // the touch screen shown alone (a cursor out, the party): mirrored before
            bottomAlone.name = "bottom";
            bottomAlone.items = { FullScreen(1) };
            bottomAlone.softBars = true;
            bottomAlone.bgScreen = 1;
            menus.push_back(bottomAlone);
        }
        {
            Scene dex; // a picture made from the bottom screen (the Pokedex's cover)
            dex.name = "pokedex-cover";
            dex.items = { FullScreen(2) };
            dex.redrawSkip[1] = 3;
            dex.extraRows[1] = 8;
            menus.push_back(dex);
        }
        {
            Scene field; // the widened field with the touch screen as a panel in a corner (minimised)
            field.name = "dowsing";
            field.wide = true;
            field.items = { FullScreen(0), FillRect(150, 100, 90, 70, 0x14141C) };
            Element panel = Crop(1, 0, 0, 256, 192);
            panel.dx = 152; panel.dy = 102; panel.scale = 0.33f;
            field.items.push_back(panel);
            field.items[0].holeCount = 1;
            field.items[0].holes[0][0] = 10; field.items[0].holes[0][1] = 10; field.items[0].holes[0][2] = 50; field.items[0].holes[0][3] = 40;
            field.black2MegaShown = true;
            menus.push_back(field);
        }
        for (Scene sc : menus)
        {
            const bool wide = sc.wide;
            const std::string name = sc.name;
            bool usesBottom = false;
            for (const Element& e : sc.items) usesBottom |= e.screen >= 1;
            assert(usesBottom);
            assert(MergedTopScreenOnly(sc));
            changedScenes++;
            CheckTopOnly(sc);
            assert(name == sc.name && wide == sc.wide && !sc.black2MegaShown);
            assert(sc.wide || sc.softBars);
            assert(!MergedTopScreenOnly(sc)); // once is enough
            // Drawn: the top screen at full height in the middle, nothing of the bottom screen anywhere.
            std::vector<uint32_t> out;
            MergedCompose(sc, all, width, 768, out);
            for (uint32_t px : out) assert((px & 0xFFFFFF) != (bottomColour & 0xFFFFFF));
            for (int y : { 0, 383, 767 }) assert((out[(size_t)y * width + width / 2] & 0xFFFFFF) == (topColour & 0xFFFFFF));
        }
        // Scenes of the top screen only are left as they are: the field, a battle, a menu of top-screen crops.
        Scene field;
        field.wide = true;
        field.items = { FullScreen(0) };
        field.items[0].holeCount = 1;
        field.weatherObj = true;
        Scene keep = field;
        assert(!MergedTopScreenOnly(field));
        assert(field.items.size() == 1 && field.items[0].holeCount == 1 && field.weatherObj && field.wide && !field.softBars);
        Scene menu = CleanMenu("start-menu", { Crop(0, 0, 0, 256, 96), Crop(0, 0, 96, 256, 96) }, view.width, 0x202020);
        const size_t pieces = menu.items.size();
        bool topOnly = true;
        for (const Element& e : menu.items) topOnly &= e.screen < 1;
        assert(topOnly);
        assert(!MergedTopScreenOnly(menu) && menu.items.size() == pieces);
        (void)keep;
    }
    assert(changedScenes == 4 * 8);
    std::cout << "PASS: DUAL SCREEN WIDE shows the top screen alone in " << changedScenes << " merged menu scenes; top-only scenes untouched\n";
}
