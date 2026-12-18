import re,sys
# From gba/: python3 tools/gen_flight.py PATH/TO/GameDataRecordsGen.kt > flight_records.tmp && mv flight_records.tmp frontend/flight_records.h
# Generated with PokeDaisy 1.5.1 (0040e61f).
def strip_comments(text):
    # Kotlin block comments can nest and contain braces or line comments.
    parts=[]
    start=depth=0
    for token in re.finditer(r'//|/\*|\*/',text):
        if token.start()<start: continue
        if depth:
            if token[0]=='/*': depth+=1
            elif token[0]=='*/':
                depth-=1
                if not depth: start=token.end()
        elif token[0]!='*/':
            parts.append(text[start:token.start()])
            if token[0]=='/*': depth=1
            else:
                start=text.find('\n',token.end())
                if start<0: return ' '.join(parts)
    if depth: sys.exit('Unclosed block comment in flight data')
    return ' '.join(parts+[text[start:]])
with open(sys.argv[1],encoding='utf-8') as source:
    src=strip_comments(source.read())
NAMES=[
    ('FLIGHT_EMERALD','Emerald'),
    ('FLIGHT_RUBY','Ruby'),
    ('FLIGHT_SAPPHIRE','Sapphire'),
    ('FLIGHT_FIRERED_REV0','FireRed'),
    ('FLIGHT_FIRERED_REV1','FireRed'),
    ('FLIGHT_ULTRA_VIOLET','Ultra Violet'),
    ('FLIGHT_LEAFGREEN_REV0','LeafGreen'),
    ('FLIGHT_LEAFGREEN_REV1','LeafGreen'),
]
# FlightFind takes the first match. When adding a hack, check for shared
# function CRCs with different layouts (e.g. Ash Gray and Ghost Grey).
# For FireRed rev 0 and Ultra Violet, check the map lookup (gMapGroups
# literal at +0x14) and the bird's field effect table entry.
EXTRA_CHECKS={
    'FLIGHT_FIRERED_REV0':[(0x08055238,0x06AB6D68),(0x083A0078,0xAB5B12FB)],
    'FLIGHT_ULTRA_VIOLET':[(0x08055238,0x0B9D8332),(0x083A0078,0xAB5B12FB)],
}
def record(name):
    # Stay inside this lazy block: a copy inherits all fields it omits.
    prefix='val %s: FlightFns by lazy {'%name
    start=src.index(prefix)+len(prefix)
    block=src[start:src.index('}',start)].strip()
    m=re.fullmatch(r'(?:FlightFns|(\w+)\.copy)\((.*)\)',block,re.S)
    if not m: raise ValueError('Unsupported flight record: '+name)
    fields=record(m.group(1)) if m.group(1) else {}
    fields.update(parse(m.group(2)))
    return fields
def parse(b):
    out={};d=0;cur=''
    parts=[]
    for c in b:
        if c in '([':d+=1
        if c in ')]':d-=1
        if c==',' and d==0: parts.append(cur);cur=''
        else: cur+=c
    parts.append(cur)
    for p in parts:
        p=p.strip()
        if not p: continue
        k,v=p.split('=',1); out[k.strip()]=v.strip()
    return out
def num(v):
    v=v.strip().rstrip('L')
    if v in('true','false'):return 1 if v=='true' else 0
    return int(v,0)
def lst(v):
    v=v.strip()
    if v.startswith('emptyList'):return []
    m=re.match(r'(listOf|setOf)\((.*)\)$',v,re.S)
    return [num(x) for x in m.group(2).split(',') if x.strip()]
order='objectEvents playerAvatar sprites vmap connectionFlags saveBlock2Ptr main cb2Overworld lockByte paletteFade lockControls unlockControls createSprite destroySprite startSpriteAnim birdTemplate behaviorAt collisionAt elevationAt objectAt playSe seFly seFailure walkFast walkFaster spriteOffset walkCurrent walkSlide mapHeader mapGroups drawMetatileAt riderTemplate riderGfx spriteDummy riderAnim scratch drawView spriteOffsetY mapGroupsXor birdPalette birdPaletteTag objSpriteId followerRemove followerUpdate mapGridUndefined VEHICLE'.split()
fnorder='lockControls unlockControls createSprite destroySprite startSpriteAnim behaviorAt collisionAt elevationAt objectAt playSe drawMetatileAt'.split()
opt='riderTemplate riderGfx drawView birdPalette followerRemove followerUpdate'.split()
profiles=[]
rows=[]
for n,label in NAMES:
    a=record(n)
    w=[]
    for k in order:
        if k=='VEHICLE': w.append(0); continue
        w.append(num(a[k]) if k in a else 0)
    ids=(lst(a.get('noFly','emptyList()'))[:4]+[0xFFFF]*4)[:4]
    w+= [ids[0]|ids[1]<<16, ids[2]|ids[3]<<16]
    land=[0]*8
    for b in lst(a['landOk']): land[b//32]|=1<<(b%32)
    w+=land
    if len(w)!=56:
        sys.exit(f'{n}: expected 56 flight words, got {len(w)}')
    fns=[num(a[k]) for k in fnorder]+[num(a[k]) for k in opt if k in a and num(a[k])]
    crcs=lst(a['codeCrcs'])
    if len(fns)!=len(crcs):
        sys.exit(f'{n}: {len(fns)} function addresses but {len(crcs)} CRCs')
    for addr,crc in EXTRA_CHECKS.get(n,()):
        fns.append(addr)
        crcs.append(crc)
    if len(fns)>17:
        sys.exit(f'{n}: {len(fns)} CRC checks exceed the limit of 17')
    sb=num(a['saveBlock1Ptr']); st=num(a.get('saveBlockStatic','false'))
    # FlightFind ignores the Thumb bit and takes the first matching record.
    base=set()
    checks={}
    for i,(addr,crc) in enumerate(zip(fns,crcs)):
        addr &= 0xFFFFFFFE
        crc &= 0xFFFFFFFF
        if addr in checks and checks[addr]!=crc:
            sys.exit(f'{n}: conflicting CRCs at 0x{addr:08X}')
        checks[addr]=crc
        if i<len(fnorder): base.add((addr,crc))
    # Optional functions and extra checks at unrelated addresses can both pass.
    # Also guard against one required function being relocated in a hack.
    layout=([v & 0xFFFFFFFF for v in w],sb,st)
    for other,other_base,signature,config in profiles:
        if layout==config: continue
        if len(base-signature.items())>1 and len(other_base-checks.items())>1: continue
        if not any(checks[k]!=signature[k] for k in checks.keys() & signature.keys()):
            sys.exit(f'Ambiguous flight profiles {other} and {n}: add distinguishing CRCs '
                     'at a shared address in EXTRA_CHECKS.')
    profiles.append((n,base,checks,layout))
    f=lambda L: ', '.join('0x%08X'%(x&0xFFFFFFFF) for x in L)
    rows.append('    { "%s", { %s },\n      { %s },\n      { %s }, %d, 0x%08X, %s },'%(label,f(w),f(fns),f(crcs),len(fns),sb,'true' if st else 'false'))
print('// Generated by tools/gen_flight.py from PokeDaisy\'s gamedata (GameDataRecordsGen.kt\'s FLIGHT_* records; GPL 3): FREE')
print('// FLIGHT\'s addresses for the English games, in pk_flight.h\'s order (the vehicle word 0), then the ROM regions the')
print('// CRCs check. Do not edit.')
print('#pragma once\n#include <cstdint>\nextern \"C\" {\n#include \"pokedaisy/pk_flight.h\"\n}\nnamespace GbaFlight {\nstruct Record { const char* name; uint32_t words[PK_FLIGHT_WORDS]; uint32_t fns[17]; uint32_t crcs[17]; int nfns; uint32_t saveBlock1; bool staticBlocks; };')
print('inline const Record kRecords[] = {')
print(*rows,sep='\n')
print('};\n} // namespace GbaFlight')
