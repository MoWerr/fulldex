from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


def run_cpp(name):
    with tempfile.TemporaryDirectory(prefix='fulldex-accents-') as folder:
        binary = Path(folder) / name
        subprocess.run(['c++', '-std=c++17', '-pthread', '-I' + str(ROOT / 'frontend'),
                        str(ROOT / 'tests' / (name + '.cpp')), '-o', str(binary)], check=True)
        env = dict(os.environ, HOME=folder, XDG_DATA_HOME=folder, XDG_CONFIG_HOME=folder)
        subprocess.run([str(binary), folder], check=True, timeout=60, env=env)


class RomAccentTests(unittest.TestCase):
    @unittest.skipUnless(sys.platform.startswith('linux') and shutil.which('c++'), 'Linux compiler required')
    def test_3ds_dump_with_an_accent_in_its_name_is_listed(self):
        # (NFC and NFD names, in the ROM folder and in a folder with an accent too.)
        run_cpp("test_n3ds_accent_names")

    @unittest.skipUnless(shutil.which('c++'), 'C++ compiler required')
    def test_rom_txt_is_the_paths_utf8_bytes(self):
        run_cpp("test_rom_txt")

    def test_put_on_my_switch_does_not_let_echo_write_the_dump_path(self):
        # cmd.exe's echo writes in the console's code page (850 on a German Windows): an accent in the dump's
        # name was no longer UTF-8 in game/rom.txt. FullDex writes the note itself (rom_txt.h).
        source = (ROOT / 'frontend/n3ds_setup.h').read_text(encoding='utf-8')
        self.assertIsNone(re.search(r'>\s*\\"[^"]*rom\.txt\\"\s*echo\s*%FD_', source),
                          'a batch file must not echo the dump path into rom.txt')
        self.assertIn('RomTxt::Write(', source)
        self.assertIn('#include "rom_txt.h"', source)


if __name__ == '__main__':
    unittest.main()
