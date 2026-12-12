#!/usr/bin/env python3
"""Make frontend/hub_egg_groups.h: each species' two Egg Groups and gender ratio (to 649), from PKHeX's Black 2 /
White 2 personal table (PKHeX.Core/Resources/byte/personal/personal_b2w2; kwsch and contributors, GPL-3.0).
Usage: python3 tools/hub/mkeggs.py <PKHeX checkout> [out.h]"""
import os, sys
d = open(os.path.join(sys.argv[1], 'PKHeX.Core', 'Resources', 'byte', 'personal', 'personal_b2w2'), 'rb').read()
out = sys.argv[2] if len(sys.argv) > 2 else 'frontend/hub_egg_groups.h'
rows = []
for s in range(650):
    e = d[s * 0x4C:(s + 1) * 0x4C]
    rows.append('{%d,%d,%d}' % (e[0x16], e[0x17], e[0x12]))
w = ['#pragma once',
     '// EGG GROUPS (made by tools/hub/mkeggs.py: do not edit): each species\' two Egg Groups and its gender ratio (0 male only,',
     '// 254 female only, 255 genderless), by national number to 649, from PKHeX\'s Black 2 / White 2 personal table',
     '// (kwsch and contributors, GPL-3.0). Group 13 is Ditto, 15 is Undiscovered (cannot breed).',
     'struct HubEggInfo { unsigned char group1, group2, gender; };',
     'static const HubEggInfo kHubEggInfo[650] = {']
for i in range(0, 650, 16):
    w.append('    ' + ','.join(rows[i:i + 16]) + ',')
w.append('};')
open(out, 'w', newline='\n').write('\n'.join(w) + '\n')
print('wrote', out)
