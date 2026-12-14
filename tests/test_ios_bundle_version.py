"""The iPhone and iPad app's version and build number (tools/ios/bundle_version.py).

Every iOS release up to 1.9.2 said version 1.0, build 1, so AltStore and SideStore never saw
an update. These check that the build now takes FullDex's version from frontend/version.h,
that the build number only goes up, and that the check rejects a wrong Info.plist."""
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOL = os.path.join(ROOT, 'tools', 'ios', 'bundle_version.py')
sys.path.insert(0, os.path.join(ROOT, 'tools', 'ios'))
import bundle_version as bv  # noqa: E402


def plist(version, build, bundle_id=bv.BUNDLE_ID):
    return plistlib.dumps({
        'CFBundleShortVersionString': version,
        'CFBundleVersion': build,
        'CFBundleIdentifier': bundle_id,
    })


class Numbers(unittest.TestCase):
    def test_build_numbers(self):
        self.assertEqual(bv.build_number('1.9.2'), 10902)
        self.assertEqual(bv.build_number('1.9.3'), 10903)
        self.assertEqual(bv.build_number('1.9'), 10900)
        self.assertEqual(bv.build_number('1.10.0'), 11000)
        self.assertEqual(bv.build_number('2.0.0'), 20000)
        self.assertEqual(bv.build_number('2.0'), 20000)

    def test_build_numbers_only_go_up(self):
        releases = ['1.6', '1.7', '1.8', '1.9', '1.9.1', '1.9.2', '1.9.3', '1.9.10',
                    '1.10', '1.99.99', '2.0', '2.0.1', '10.0']
        numbers = [bv.build_number(v) for v in releases]
        self.assertEqual(numbers, sorted(numbers))
        self.assertEqual(len(set(numbers)), len(numbers))
        # Above the build 1 that 1.9.2 and earlier shipped with.
        self.assertTrue(all(n > 1 for n in numbers))

    def test_bad_versions(self):
        for bad in ['', 'v1.9.2', '1', '1.9.2-rc1', '1.100.0', '1.9.100', 'one']:
            with self.assertRaises(bv.VersionError, msg=bad):
                bv.build_number(bad)


class Source(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        os.makedirs(os.path.join(self.tmp, 'frontend'))

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def write_version(self, v):
        with open(os.path.join(self.tmp, 'frontend', 'version.h'), 'w') as f:
            f.write('#pragma once\n#ifndef FULLDEX_VERSION\n#define FULLDEX_VERSION "%s"\n#endif\n' % v)

    def test_reads_version_h(self):
        self.write_version('1.9.3')
        self.assertEqual(bv.release_version(self.tmp, env={}, tags=[]), ('1.9.3', 'frontend/version.h'))

    def test_tag_must_agree(self):
        self.write_version('1.9.2')
        with self.assertRaises(bv.VersionError):
            bv.release_version(self.tmp, env={}, tags=['v1.9.3'])
        self.assertEqual(bv.release_version(self.tmp, env={}, tags=['v1.9.2'])[0], '1.9.2')

    def test_tag_v1_9_0_matches_1_9(self):
        self.write_version('1.9')
        self.assertEqual(bv.release_version(self.tmp, env={}, tags=['v1.9.0'])[0], '1.9')

    def test_override(self):
        self.write_version('1.9.2')
        self.assertEqual(bv.release_version(self.tmp, env={'SSR_IOS_VERSION': '1.9.4'}, tags=['v1.9.3']),
                         ('1.9.4', 'SSR_IOS_VERSION'))

    def test_repo_version_is_valid(self):
        v = bv.version_h(ROOT)
        self.assertGreater(bv.build_number(v), 1)


class Check(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.version = bv.version_h(ROOT)
        self.build = str(bv.build_number(self.version))
        self.env = dict(os.environ)
        for k in ('SSR_IOS_VERSION', 'SSR_IOS_RELEASE', 'GITHUB_REF'):
            self.env.pop(k, None)

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def run_check(self, path, *extra, **env):
        e = dict(self.env)
        e.update(env)
        return subprocess.run([sys.executable, TOOL, '--check', path] + list(extra),
                              capture_output=True, text=True, env=e, cwd=ROOT)

    def test_plist_app_and_ipa(self):
        p = os.path.join(self.tmp, 'Info.plist')
        with open(p, 'wb') as f:
            f.write(plist(self.version, self.build))
        r = self.run_check(p)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn('version=%s' % self.version, r.stdout)
        self.assertIn('buildVersion=%s' % self.build, r.stdout)
        app = os.path.join(self.tmp, 'Pokemon Fulldex.app')
        os.makedirs(app)
        shutil.copy(p, os.path.join(app, 'Info.plist'))
        self.assertEqual(self.run_check(app).returncode, 0)
        ipa = os.path.join(self.tmp, 'pokemon-ds-wide-ios.ipa')
        with zipfile.ZipFile(ipa, 'w') as z:
            z.writestr('Payload/Pokemon Fulldex.app/Info.plist', plist(self.version, self.build))
            z.writestr('Payload/Pokemon Fulldex.app/pokemon-ds-wide', b'x')
        r = self.run_check(ipa)
        self.assertEqual(r.returncode, 0, r.stderr)

    def test_binary_plist_in_ipa(self):
        ipa = os.path.join(self.tmp, 'b.ipa')
        data = plistlib.dumps({'CFBundleShortVersionString': self.version, 'CFBundleVersion': self.build,
                               'CFBundleIdentifier': bv.BUNDLE_ID}, fmt=plistlib.FMT_BINARY)
        with zipfile.ZipFile(ipa, 'w') as z:
            z.writestr('Payload/Pokemon Fulldex.app/Info.plist', data)
        self.assertEqual(self.run_check(ipa).returncode, 0)

    def test_old_fixed_1_0_1_fails(self):
        p = os.path.join(self.tmp, 'Info.plist')
        with open(p, 'wb') as f:
            f.write(plist('1.0', '1'))
        r = self.run_check(p)
        self.assertEqual(r.returncode, 1)
        self.assertIn('CFBundleShortVersionString is "1.0"', r.stderr)
        self.assertIn('CFBundleVersion is "1"', r.stderr)

    def test_wrong_build_or_bundle_id_fails(self):
        p = os.path.join(self.tmp, 'Info.plist')
        with open(p, 'wb') as f:
            f.write(plist(self.version, '1'))
        self.assertEqual(self.run_check(p).returncode, 1)
        with open(p, 'wb') as f:
            f.write(plist(self.version, self.build, 'com.example.other'))
        self.assertEqual(self.run_check(p).returncode, 1)

    def test_release_argument_and_tag_ref(self):
        p = os.path.join(self.tmp, 'Info.plist')
        with open(p, 'wb') as f:
            f.write(plist(self.version, self.build))
        self.assertEqual(self.run_check(p, '--release', self.version).returncode, 0)
        self.assertEqual(self.run_check(p, '--release', '99.0.0').returncode, 1)
        self.assertEqual(self.run_check(p, GITHUB_REF='refs/tags/v99.0.0').returncode, 1)
        self.assertEqual(self.run_check(p, GITHUB_REF='refs/heads/release-1.9.2').returncode, 0)
        self.assertEqual(self.run_check(p, SSR_IOS_RELEASE='v' + self.version).returncode, 0)

    def test_shell_output(self):
        r = subprocess.run([sys.executable, TOOL, '--shell'], capture_output=True, text=True,
                           env=self.env, cwd=ROOT)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("IOS_SHORT_VERSION='%s'" % self.version, r.stdout)
        self.assertIn("IOS_BUILD_VERSION='%s'" % self.build, r.stdout)


class BuildScript(unittest.TestCase):
    def test_build_all_uses_the_version(self):
        with open(os.path.join(ROOT, 'tools', 'ios', 'build_all.sh'), encoding='utf-8') as f:
            text = f.read()
        self.assertNotIn('<key>CFBundleShortVersionString</key><string>1.0</string>', text)
        self.assertNotIn('<key>CFBundleVersion</key><string>1</string>', text)
        self.assertIn('<key>CFBundleShortVersionString</key><string>$IOS_SHORT_VERSION</string>', text)
        self.assertIn('<key>CFBundleVersion</key><string>$IOS_BUILD_VERSION</string>', text)
        self.assertIn('bundle_version.py --shell', text)
        self.assertGreaterEqual(text.count('bundle_version.py --check'), 2)
        self.assertIn('<key>CFBundleIdentifier</key><string>io.github.mamesj.pokemonds</string>', text)

    def test_plist_template_renders(self):
        # Render just the heredoc the way bash does, with the values --shell prints.
        with open(os.path.join(ROOT, 'tools', 'ios', 'build_all.sh'), encoding='utf-8') as f:
            text = f.read()
        m = re.search(r'cat > "\$APP/Info.plist" <<PLIST\n(.*?)\nPLIST\n', text, re.S)
        self.assertIsNotNone(m)
        out = subprocess.run([sys.executable, TOOL, '--shell'], capture_output=True, text=True, cwd=ROOT)
        script = out.stdout + 'PLATFORM=iPhoneOS\nMIN_IOS=14.0\nICONS=\nGBA_DOCS=\ncat <<PLIST\n' + m.group(1) + '\nPLIST\n'
        r = subprocess.run(['bash', '-c', script], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        info = plistlib.loads(r.stdout.encode())
        self.assertEqual(info['CFBundleShortVersionString'], bv.version_h(ROOT))
        self.assertEqual(info['CFBundleVersion'], str(bv.build_number(bv.version_h(ROOT))))


if __name__ == '__main__':
    unittest.main()
