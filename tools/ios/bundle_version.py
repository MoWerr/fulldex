#!/usr/bin/env python3
"""The iPhone and iPad app's version and build number (its Info.plist).

tools/ios/build_all.sh writes Info.plist itself (there is no Xcode project), and until now it
wrote a fixed CFBundleShortVersionString 1.0 and CFBundleVersion 1 into every release. AltStore
and SideStore offer an update only when the source's first version differs from the installed
app's, so no iOS release ever looked newer than the one before it.

  bundle_version.py --shell
      Prints shell assignments for build_all.sh:
        IOS_SHORT_VERSION  CFBundleShortVersionString: FullDex's version, frontend/version.h
                           (FULLDEX_VERSION, the same number the About page shows), e.g. 1.9.3
        IOS_BUILD_VERSION  CFBundleVersion: major * 10000 + minor * 100 + patch, e.g. 10903.
                           1.9 means 1.9.0. Minor and patch must be below 100, so the number
                           only goes up from one release to the next, and every release is
                           above the 1 that 1.9.2 and earlier shipped with.
        IOS_VERSION_SOURCE where the version came from.
      The version is FULLDEX_VERSION, unless SSR_IOS_VERSION names one (a test build). When
      HEAD is exactly a release tag vX.Y.Z and FULLDEX_VERSION is not that release, it stops:
      the tag and version.h disagree, and the app would carry the wrong version.

  bundle_version.py --check PATH [--release X.Y.Z]
      PATH is a built .ipa, a .app folder or an Info.plist. Fails unless its
      CFBundleShortVersionString and CFBundleVersion are the ones above, and its
      CFBundleIdentifier is io.github.mamesj.pokemonds. --release (or SSR_IOS_RELEASE, or the
      tag vX.Y.Z of GITHUB_REF when the workflow runs on a tag) also requires that version.
      Prints "version=...", "buildVersion=..." and "bundleIdentifier=..." for the AltStore entry.
"""
import os
import plistlib
import re
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
BUNDLE_ID = 'io.github.mamesj.pokemonds'
VERSION_RE = re.compile(r'^(\d+)\.(\d+)(?:\.(\d+))?$')
TAG_RE = re.compile(r'^v(\d+)\.(\d+)(?:\.(\d+))?$')


class VersionError(Exception):
    pass


def parse(version):
    m = VERSION_RE.match(version.strip())
    if not m:
        raise VersionError('version "%s" is not MAJOR.MINOR or MAJOR.MINOR.PATCH' % version)
    major, minor, patch = int(m.group(1)), int(m.group(2)), int(m.group(3) or 0)
    if minor > 99 or patch > 99:
        raise VersionError('version "%s": minor and patch must be below 100 for the build number' % version)
    return major, minor, patch


def build_number(version):
    major, minor, patch = parse(version)
    return major * 10000 + minor * 100 + patch


def same_release(a, b):
    return parse(a) == parse(b)


def version_h(root=ROOT):
    path = os.path.join(root, 'frontend', 'version.h')
    try:
        with open(path, encoding='utf-8') as f:
            text = f.read()
    except OSError as e:
        raise VersionError('cannot read %s: %s' % (path, e))
    found = re.findall(r'^\s*#define\s+FULLDEX_VERSION\s+"([^"]*)"', text, re.M)
    if len(found) != 1:
        raise VersionError('%s: expected one #define FULLDEX_VERSION "...", found %d' % (path, len(found)))
    return found[0]


def head_release_tags(root=ROOT):
    try:
        out = subprocess.run(['git', '-C', root, 'tag', '--points-at', 'HEAD'],
                             capture_output=True, text=True, timeout=30)
    except (OSError, subprocess.SubprocessError):
        return []
    if out.returncode != 0:
        return []
    return [t.strip() for t in out.stdout.splitlines() if TAG_RE.match(t.strip())]


def release_version(root=ROOT, env=None, tags=None):
    """(version, source)"""
    env = os.environ if env is None else env
    override = env.get('SSR_IOS_VERSION', '').strip()
    if override:
        parse(override)
        return override, 'SSR_IOS_VERSION'
    version = version_h(root)
    parse(version)
    tags = head_release_tags(root) if tags is None else tags
    if tags and not any(same_release(t[1:], version) for t in tags):
        raise VersionError('HEAD is tagged %s but frontend/version.h says FULLDEX_VERSION "%s": '
                           'set version.h to the release being built, or SSR_IOS_VERSION for a test build'
                           % (', '.join(tags), version))
    return version, 'frontend/version.h'


def read_plist(path):
    if os.path.isdir(path):
        path = os.path.join(path, 'Info.plist')
    if zipfile.is_zipfile(path) and not path.endswith('.plist'):
        with zipfile.ZipFile(path) as z:
            names = [n for n in z.namelist() if re.match(r'^Payload/[^/]+\.app/Info\.plist$', n)]
            if len(names) != 1:
                raise VersionError('%s: expected one Payload/*.app/Info.plist, found %d' % (path, len(names)))
            return plistlib.loads(z.read(names[0]))
    with open(path, 'rb') as f:
        return plistlib.load(f)


def expected_release(arg, env=None):
    env = os.environ if env is None else env
    if arg:
        return arg.lstrip('v') if TAG_RE.match(arg) else arg
    if env.get('SSR_IOS_RELEASE', '').strip():
        return env['SSR_IOS_RELEASE'].strip().lstrip('v')
    ref = env.get('GITHUB_REF', '')
    if ref.startswith('refs/tags/') and TAG_RE.match(ref[len('refs/tags/'):]):
        return ref[len('refs/tags/v'):]
    return None


def check(path, release=None, root=ROOT):
    version, source = release_version(root)
    build = build_number(version)
    info = read_plist(path)
    problems = []
    got_v = str(info.get('CFBundleShortVersionString', ''))
    got_b = str(info.get('CFBundleVersion', ''))
    got_id = str(info.get('CFBundleIdentifier', ''))
    if got_v != version:
        problems.append('CFBundleShortVersionString is "%s", expected "%s" (from %s)' % (got_v, version, source))
    if got_b != str(build):
        problems.append('CFBundleVersion is "%s", expected "%d" (from %s)' % (got_b, build, source))
    if got_id != BUNDLE_ID:
        problems.append('CFBundleIdentifier is "%s", expected "%s"' % (got_id, BUNDLE_ID))
    if release and not same_release(release, version):
        problems.append('the release is %s but %s says "%s"' % (release, source, version))
    print('version=%s\nbuildVersion=%s\nbundleIdentifier=%s' % (got_v, got_b, got_id))
    for p in problems:
        print('FAILED: %s: %s' % (path, p), file=sys.stderr)
    if not problems:
        print('ok: %s is FullDex %s (%d)' % (os.path.basename(path.rstrip('/')), got_v, build))
    return 1 if problems else 0


def shell_quote(s):
    return "'" + s.replace("'", "'\\''") + "'"


def main(argv):
    try:
        if len(argv) >= 1 and argv[0] == '--shell':
            version, source = release_version()
            print('IOS_SHORT_VERSION=%s' % shell_quote(version))
            print('IOS_BUILD_VERSION=%s' % shell_quote(str(build_number(version))))
            print('IOS_VERSION_SOURCE=%s' % shell_quote(source))
            return 0
        if len(argv) >= 2 and argv[0] == '--check':
            release = None
            if len(argv) == 4 and argv[2] == '--release':
                release = argv[3]
            elif len(argv) != 2:
                raise VersionError('usage: bundle_version.py --check PATH [--release X.Y.Z]')
            return check(argv[1], expected_release(release))
        print(__doc__, file=sys.stderr)
        return 2
    except VersionError as e:
        print('FAILED: %s' % e, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
