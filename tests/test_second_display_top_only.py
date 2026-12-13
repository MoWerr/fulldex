from pathlib import Path
import os,re,shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class SecondDisplayTopOnlyTests(unittest.TestCase):
    """#340: a dual-screen handheld with the bottom screen on its second display (EXTRA TOUCH) and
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
if __name__=='__main__':
    unittest.main()
