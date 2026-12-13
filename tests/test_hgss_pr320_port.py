"""PR #320 (HeartGold and SoulSilver widescreen) source and arithmetic checks that need no ROM.

BattleEntryOffset (melonDS/src/GPU3D_Wide.h) is read from the header and evaluated here, so a change to the
slide arithmetic fails this test. The rest checks that the pieces of the port stay wired together and that
Platinum's own battle reset condition was kept beside the HeartGold and SoulSilver one."""
from pathlib import Path
import re, unittest

ROOT = Path(__file__).resolve().parents[1]
def src(p): return (ROOT / p).read_text(encoding='utf-8')
WIDE_H = src('melonDS/src/GPU3D_Wide.h')
WIDE_CPP = src('melonDS/src/GPU3D_Wide.cpp')
MERGED = src('frontend/merged.h')
BATTLE = src('frontend/battlewide.h')
MAIN = src('frontend/main.cpp')

def battle_entry_offset():
    m = re.search(r'inline int BattleEntryOffset\(int center, int extra\)\s*\{\s*'
                  r'const int progress = center \+ 64;\s*'
                  r'return progress <= 0 \? 0 : progress >= 256 \? extra : extra \* progress / 256;\s*\}', WIDE_H)
    assert m, 'BattleEntryOffset changed shape: update this test with it'
    def f(center, extra):
        progress = center + 64
        return 0 if progress <= 0 else extra if progress >= 256 else extra * progress // 256
    return f

class BattleEntryOffsetTests(unittest.TestCase):
    def setUp(self): self.f = battle_entry_offset()
    def test_ends_of_the_slide(self):
        # The far platform slides from centre X = -64 to X = 192: no extra travel before, all of it after.
        for extra in (0, 20, 64, 128):
            self.assertEqual(self.f(-64, extra), 0)
            self.assertEqual(self.f(-200, extra), 0)
            self.assertEqual(self.f(192, extra), extra)
            self.assertEqual(self.f(400, extra), extra)
    def test_grows_with_the_slide_and_stays_in_range(self):
        for extra in (20, 64, 128):
            last = -1
            for c in range(-64, 193):
                v = self.f(c, extra)
                self.assertGreaterEqual(v, last)
                self.assertTrue(0 <= v <= extra)
                last = v
    def test_halfway(self):
        self.assertEqual(self.f(64, 64), 32)

class WiringTests(unittest.TestCase):
    def test_shutter_bands_reach_the_edge_continuation(self):
        self.assertIn('uint8_t edgeBand[2][192]', MERGED)
        self.assertIn('uint32_t edgeBandColor[2][192]', MERGED)
        self.assertIn('scene.edgeBand[side][sy]', MERGED)
        self.assertIn('sectionActive("OVY_120")', MAIN)
        self.assertIn('sc.edgeBand[0][y]', MAIN)
    def test_battle_entry_width_reaches_both_replays(self):
        self.assertIn('int BattleEntryWidth = 0;', WIDE_H)
        self.assertEqual(WIDE_CPP.count('Wide.BattleEntryWidth'), 3)
        self.assertIn('BattleEntryWidth = Wide.BattleEntryWidth;', WIDE_CPP)
        self.assertIn('melonDS::Wide.BattleEntryWidth =', MAIN)
        self.assertIn('C.wideEntry = Wide.BattleEntryWidth > 0', BATTLE)
        self.assertIn('bool Opening() const', BATTLE)
    def test_tree_cards_are_ordered_only_on_the_wide_replay(self):
        self.assertIn('static void OrderCoplanarCards(Polygon** list, u32 count)', WIDE_CPP)
        self.assertIn('if (xnum != xden) OrderCoplanarCards(list, g.NumOpaquePolygons);', WIDE_CPP)
    def test_fly_return_keeps_the_x_menu_off_the_cut_in(self):
        for needle in ('unsigned lastFlyMapFrame = 0;', 'appActive("TownMap")', 'const bool flyReturn =',
                       'bool menuOpen = merged && !flyReturn &&'):
            self.assertIn(needle, MAIN)
    def test_renderer_stays_ready_across_menus(self):
        for name in ('"pokedex-page"', '"pc-box"', '"battle-submenu"', '"choice"'):
            self.assertIn(name, MAIN[MAIN.index('static const char* const keepNames[]'):][:600])
        self.assertIn('const bool hgssKeepWide =', MAIN)
    def test_battle_reset_keeps_platinum_and_adds_hgss_screens(self):
        i = MAIN.index('battleWide.Reset();')
        block = MAIN[i - 900:i]
        self.assertIn('pt.on && scene.name', block)
        self.assertIn('"one-screen"', block)
        for name in ('"battle-submenu"', '"summary"', '"naming"'):
            self.assertIn(name, block)
    def test_party_ball_crop_and_screens_kept_together(self):
        self.assertIn('auto putBall = [&](int i, int size, float x, float y, float scale)', MAIN)
        self.assertIn('void KeepScreens()', MAIN)
        self.assertIn('if (emuSpeed > 1) pendingJob.KeepScreens();', MAIN)
    def test_effect_background_flag_is_set_either_way(self):
        self.assertIn('l.emptyHalf = one[0] != one[1] && kinds[one[0] ? 1 : 0] >= 8 ? (one[0] ? 0 : 1) : -1;', BATTLE)
    def test_no_long_dashes_in_the_ported_files(self):
        for name, text in (('GPU3D_Wide.h', WIDE_H), ('GPU3D_Wide.cpp', WIDE_CPP), ('merged.h', MERGED), ('battlewide.h', BATTLE)):
            self.assertNotRegex(text, '[\u2013\u2014]', name)

if __name__ == '__main__':
    unittest.main()
