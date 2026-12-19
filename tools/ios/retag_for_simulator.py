#!/usr/bin/env python3
"""Marks an iPhone (arm64) static library's objects as the iOS Simulator's, so the Simulator build can link it.

    python3 tools/ios/retag_for_simulator.py IN.a OUT.a

The iOS engine kit's libomega_ios.a (the 3DS games) is built for iPhones and iPads only. On an Apple
silicon Mac the Simulator runs the same arm64 code, but the linker refuses an object built "for iOS"
in a Simulator program. The code is the same; only each object's platform differs (LC_BUILD_VERSION
platform 2, iOS, where the Simulator's is 7). This changes that number in every object of the archive,
in place (each object keeps its size, so the archive's symbol table stays right). An older
LC_VERSION_MIN_IPHONEOS (iOS 11 and before) is made an LC_BUILD_VERSION where the object has 8 free
bytes after its load commands, and stops it with a message where it has not.
The minimum iOS is raised to 14.0 where lower (the arm64 Simulator's own minimum).

For a test in the Simulator only: never for a download. A thin arm64 archive (lipo -thin arm64 first).
"""
import struct
import sys

MH_MAGIC_64 = 0xFEEDFACF
LC_SEGMENT_64 = 0x19
LC_VERSION_MIN_IPHONEOS = 0x25
LC_BUILD_VERSION = 0x32
PLATFORM_IOS = 2
PLATFORM_IOSSIMULATOR = 7
MIN_SIM = 14 << 16  # (14.0, as Mach-O writes versions: xxxx.yy.zz)


def first_data_offset(buf, base, ncmds):
    """Where the first section's bytes start (relative to the object): the room the load commands have."""
    at = base + 32
    lowest = None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', buf, at)
        if cmd == LC_SEGMENT_64:
            nsects = struct.unpack_from('<I', buf, at + 64)[0]
            for s in range(nsects):
                sect = at + 72 + s * 80
                offset = struct.unpack_from('<I', buf, sect + 48)[0]
                flags = struct.unpack_from('<I', buf, sect + 64)[0]
                if offset and (flags & 0xFF) not in (0x1, 0xC, 0x12):  # (not zerofill: those have no bytes)
                    lowest = offset if lowest is None else min(lowest, offset)
        at += size
    return lowest


def retag(buf, base, end, name):
    """One Mach-O object at buf[base:end]: its platform made the Simulator's. Returns what was done."""
    magic, cpu, _sub, _ftype, ncmds, sizeofcmds, _flags, _res = struct.unpack_from('<IiiIIIII', buf, base)
    if magic != MH_MAGIC_64:
        return 'skip'
    if cpu != 0x0100000C:  # (CPU_TYPE_ARM64)
        raise SystemExit('%s: not arm64 (cpu type %#x): lipo -thin arm64 the library first' % (name, cpu))
    at = base + 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', buf, at)
        if cmd == LC_BUILD_VERSION:
            platform, minos = struct.unpack_from('<II', buf, at + 8)
            if platform == PLATFORM_IOSSIMULATOR:
                return 'already'
            if platform != PLATFORM_IOS:
                raise SystemExit('%s: built for platform %d, not iOS' % (name, platform))
            struct.pack_into('<II', buf, at + 8, PLATFORM_IOSSIMULATOR, max(minos, MIN_SIM))
            return 'retagged'
        if cmd == LC_VERSION_MIN_IPHONEOS:
            # (16 bytes become a 24-byte LC_BUILD_VERSION: the commands after it move 8 bytes on, into the
            # free space before the first section, which must be there and empty.)
            version, sdk = struct.unpack_from('<II', buf, at + 8)
            cmds_end = base + 32 + sizeofcmds
            data = first_data_offset(buf, base, ncmds)
            room = (base + data if data is not None else end) - cmds_end
            if room < 8 or any(buf[cmds_end:cmds_end + 8]):
                raise SystemExit('%s: built for iOS 11 or older (LC_VERSION_MIN_IPHONEOS) with no room to change that: build the kit for iOS 12 or newer' % name)
            rest = bytes(buf[at + 16:cmds_end])
            struct.pack_into('<IIIIII', buf, at, LC_BUILD_VERSION, 24, PLATFORM_IOSSIMULATOR, max(version, MIN_SIM), sdk, 0)
            buf[at + 24:at + 24 + len(rest)] = rest
            struct.pack_into('<I', buf, base + 20, sizeofcmds + 8)
            return 'converted'
        at += size
    return 'untagged'  # (no platform at all, as some assembled objects: the linker takes those as they are)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    buf = bytearray(open(sys.argv[1], 'rb').read())
    if struct.unpack_from('>I', buf, 0)[0] in (0xCAFEBABE, 0xCAFEBABF):
        raise SystemExit('%s is a universal library: lipo -thin arm64 it first' % sys.argv[1])
    if struct.unpack_from('<I', buf, 0)[0] == MH_MAGIC_64:  # (a single object, not an archive)
        print('%s: %s' % (sys.argv[1], retag(buf, 0, len(buf), sys.argv[1])))
        open(sys.argv[2], 'wb').write(buf)
        return
    if bytes(buf[:8]) != b'!<arch>\n':
        raise SystemExit('%s: not a static library (ar archive)' % sys.argv[1])
    at = 8
    counts = {}
    while at + 60 <= len(buf):
        header = bytes(buf[at:at + 60])
        if header[58:60] != b'`\n':
            raise SystemExit('%s: a broken archive member header at %d' % (sys.argv[1], at))
        name = header[:16].decode('ascii', 'replace').strip()
        size = int(header[48:58].decode('ascii').strip())
        data = at + 60
        skip = 0
        if name.startswith('#1/'):  # (BSD: the long name is the first bytes of the member)
            skip = int(name[3:])
            name = bytes(buf[data:data + skip]).rstrip(b'\0').decode('utf-8', 'replace')
        if not name.startswith('__.SYMDEF') and name != '/':
            what = retag(buf, data + skip, data + size, name)
            counts[what] = counts.get(what, 0) + 1
        at = data + size + (size & 1)
    open(sys.argv[2], 'wb').write(buf)
    print('%s: %s' % (sys.argv[2], ', '.join('%d %s' % (n, k) for k, n in sorted(counts.items())) or 'no objects'))
    if not counts.get('retagged') and not counts.get('converted') and not counts.get('already'):
        raise SystemExit('no arm64 iOS objects in %s' % sys.argv[1])


if __name__ == '__main__':
    main()
