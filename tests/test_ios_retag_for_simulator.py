"""The iOS engine kit made the Simulator's (tools/ios/retag_for_simulator.py).

The kit's libomega_ios.a is built for iPhones only; for a Simulator build on an Apple silicon Mac
each object's platform is changed from iOS to the Simulator's, in place. These check that every
object of a BSD archive (long names too) is changed and nothing else in it, that it can be run
twice, and that what it cannot do (an Intel object, a universal library) stops it."""
import os
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOL = os.path.join(ROOT, 'tools', 'ios', 'retag_for_simulator.py')


def macho(platform=2, minos=14 << 16, cpu=0x0100000C, body=b'\x1f\x20\x03\xd5' * 4):
    """A small arm64 object: its header, one LC_BUILD_VERSION, then some bytes standing for its code."""
    cmd = struct.pack('<IIIIII', 0x32, 24, platform, minos, 18 << 16, 0)
    header = struct.pack('<IiiIIIII', 0xFEEDFACF, cpu, 0, 1, 1, len(cmd), 0, 0)
    return header + cmd + body


def archive(members):
    out = b'!<arch>\n'
    for name, data in members:
        raw = name.encode()
        if len(raw) > 15:  # (BSD: a long name goes before the data, its length in the header)
            pad = raw + b'\0' * ((8 - len(raw) % 8) % 8)
            head, data = ('#1/%d' % len(pad)).encode(), pad + data
        else:
            head = raw
        out += head.ljust(16) + b'0'.ljust(12) + b'0'.ljust(6) + b'0'.ljust(6) + b'644'.ljust(8) + str(len(data)).encode().ljust(10) + b'`\n'
        out += data + (b'\n' if len(data) & 1 else b'')
    return out


def platforms(blob):
    found = []
    at = 0
    while True:
        at = blob.find(struct.pack('<II', 0x32, 24), at)
        if at < 0:
            return found
        found.append(struct.unpack_from('<II', blob, at + 8))
        at += 8


class Retag(unittest.TestCase):
    def run_tool(self, data):
        with tempfile.TemporaryDirectory() as d:
            src, dst = os.path.join(d, 'in.a'), os.path.join(d, 'out.a')
            with open(src, 'wb') as f:
                f.write(data)
            r = subprocess.run([sys.executable, TOOL, src, dst], capture_output=True, text=True)
            out = open(dst, 'rb').read() if os.path.exists(dst) else None
            return r, out

    def test_every_object_made_the_simulators(self):
        lib = archive([('__.SYMDEF SORTED', b'\0' * 8), ('a.o', macho()),
                       ('omega_ios-7d3c1f0a9b2e4c5d.omega_ios.1a2b3c-cgu.0.rcgu.o', macho(minos=12 << 16))])
        r, out = self.run_tool(lib)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(len(out), len(lib))
        self.assertEqual(platforms(out), [(7, 14 << 16), (7, 14 << 16)])
        # (only the platform and minimum changed: the rest byte for byte)
        expected = lib.replace(struct.pack('<IIII', 0x32, 24, 2, 14 << 16), struct.pack('<IIII', 0x32, 24, 7, 14 << 16))
        expected = expected.replace(struct.pack('<IIII', 0x32, 24, 2, 12 << 16), struct.pack('<IIII', 0x32, 24, 7, 14 << 16))
        self.assertEqual(out, expected)
        again, out2 = self.run_tool(out)
        self.assertEqual(again.returncode, 0, again.stderr)
        self.assertEqual(out2, out)

    def test_refuses_what_it_cannot_change(self):
        r, _ = self.run_tool(archive([('x.o', macho(cpu=0x01000007))]))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn('not arm64', r.stderr)
        r, _ = self.run_tool(archive([('m.o', macho(platform=1))]))
        self.assertNotEqual(r.returncode, 0)
        r, _ = self.run_tool(struct.pack('>II', 0xCAFEBABE, 2) + b'\0' * 64)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn('lipo -thin arm64', r.stderr)


if __name__ == '__main__':
    unittest.main()
