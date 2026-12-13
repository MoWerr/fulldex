from pathlib import Path
import json,os,re,shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class SecondDisplayTopOnlyTests(unittest.TestCase):
    """#340: a dual-screen handheld with the bottom screen on its second display (DUAL SCREEN WIDE) and
    the merged widescreen view: menus show only the top screen on the first display."""
    @unittest.skipUnless(shutil.which('c++') and shutil.which('sdl2-config'),'C++ and SDL headers required')
    def test_merged_menus_show_the_top_screen_alone(self):
        with tempfile.TemporaryDirectory(prefix='fulldex-topscreen-') as folder:
            exe=Path(folder)/'top-only'
            flags=subprocess.check_output(['sdl2-config','--cflags','--libs'],text=True).split()
            subprocess.run(['c++','-std=c++17','-I'+str(ROOT/'frontend'),str(ROOT/'tests/test_second_display_top_only.cpp'),'-o',str(exe)]+flags,check=True)
            subprocess.run([str(exe)],check=True,env=dict(os.environ,SDL_VIDEODRIVER='dummy'))
    def test_the_frame_loop_applies_it_to_the_merged_view(self):
        source=(ROOT/'frontend/main.cpp').read_text(encoding='utf-8')
        call=re.search(r'if \(merged && DsDisplayState::BottomShown\(secondScreenState\)\) MergedTopScreenOnly\(scene\);\s*\n\s*MergedPrepareEdgeWindows\(scene, screenImages\);',source)
        self.assertIsNotNone(call,'the merged scene must be made top-only before it is prepared and drawn')
        self.assertLess(source.index('const uint64_t secondScreenState'),call.start())
        self.assertLess(call.start(),source.index('job.scene = scene;'))
    # (The old name is built in two pieces so that this file does not hold it itself.)
    OLD='EXTRA'+' TOUCH'
    NEW='DUAL SCREEN WIDE'
    def test_the_mode_is_called_dual_screen_wide_everywhere(self):
        main=(ROOT/'frontend/main.cpp').read_text(encoding='utf-8')
        self.assertIn('{ "OFF", "%s", "DS SPLIT", "DS SWAPPED", "COMPANION" }'%self.NEW,main)
        self.assertIn('mode == 1 ? "%s" : "OFF"'%self.NEW,(ROOT/'frontend/android_second_screen.h').read_text(encoding='utf-8'))
        for folder in ('frontend','localisation','tools','tests','docs','android'):
            base=ROOT/folder
            if not base.exists(): continue
            for path in base.rglob('*'):
                if not path.is_file() or path.suffix.lower() not in ('.h','.cpp','.c','.py','.json','.md','.txt','.java','.kt','.xml','.cmake'): continue
                if any(part.startswith('build') for part in path.parts): continue
                self.assertNotIn(self.OLD,path.read_text(encoding='utf-8',errors='ignore'),str(path))
    def test_every_language_names_the_mode(self):
        tables=json.loads((ROOT/'localisation/translations.json').read_text(encoding='utf-8'))['tables']
        header=(ROOT/'frontend/ui_translations.h').read_text(encoding='utf-8')
        self.assertGreaterEqual(len(tables),7)
        for code,table in tables.items():
            self.assertIn(self.NEW,table,code)
            self.assertNotIn(self.OLD,table,code)
            self.assertTrue(table[self.NEW].strip(),code)
            self.assertNotEqual(table[self.NEW],self.NEW,code)
            self.assertLessEqual(len(table[self.NEW]),22,code)
            self.assertIn('{"%s", "%s"},'%(self.NEW,table[self.NEW]),header,code)
    def test_the_mode_keeps_the_widescreen_layout_on_this_display(self):
        source=(ROOT/'frontend/main.cpp').read_text(encoding='utf-8')
        hook=re.search(r'DsDisplayState::Physical\(secondScreenState\)\) effectiveLayout\.mode = [^\n]*\n(?:\s*//[^\n]*\n)*\s*else if \(DsDisplayState::BottomShown\(secondScreenState\) && !singleScreenRom && !opt\.layoutGiven\) effectiveLayout\.mode = LayoutMode::Merged;',source)
        self.assertIsNotNone(hook,'the layout must be Merged while the bottom screen is on the second display')
        self.assertLess(source.index('const bool battleLayoutOn'),hook.start())
        self.assertLess(hook.start(),source.index('const bool merged = effectiveLayout.mode == LayoutMode::Merged;'))
    def test_the_platinum_pokedex_button_names_are_not_drawn_without_the_touch_screen(self):
        source=(ROOT/'frontend/main.cpp').read_text(encoding='utf-8')
        gate=re.search(r'if \(merged && !paused && g_ptDexBtns && !DsDisplayState::BottomShown\(secondScreenState\) && !pads\.Empty\(\)',source)
        self.assertIsNotNone(gate)
        self.assertLess(source.index('const uint64_t secondScreenState'),gate.start())
if __name__=='__main__':
    unittest.main()
