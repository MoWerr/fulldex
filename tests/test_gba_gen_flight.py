import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

GENERATOR = Path(__file__).resolve().parents[1] / 'gba/tools/gen_flight.py'


class FlightGeneratorTests(unittest.TestCase):
    def generate(self, emerald='', ruby=None, count=11, firered=''):
        # A synthetic base and copies with distinct layouts. Run optimized so
        # validation that accidentally depends on Python assertions fails here.
        keys = ('lockControls unlockControls createSprite destroySprite startSpriteAnim '
                'behaviorAt collisionAt elevationAt objectAt playSe drawMetatileAt').split()
        fields = ','.join(f'{key}={0x08001000 + 32*i}' for i,key in enumerate(keys))
        crcs = ','.join(map(str,range(count)))
        source = f'''val BASE: FlightFns by lazy {{
            FlightFns({fields},saveBlock1Ptr=0,landOk=setOf(0),codeCrcs=listOf({crcs}))
        }}
        '''
        names = ('EMERALD','RUBY','SAPPHIRE','FIRERED_REV0','FIRERED_REV1',
                 'ULTRA_VIOLET','LEAFGREEN_REV0','LEAFGREEN_REV1')
        # Only the supplementary checks distinguish these two layouts.
        shared = 'lockControls=0x08003000,unlockControls=0x08003020'
        fields_by_game = {'EMERALD': emerald,
                          'FIRERED_REV0': shared + firered, 'ULTRA_VIOLET': shared}
        if ruby is not None:
            fields_by_game['RUBY'] = ruby
        for i,name in enumerate(names):
            addr = 0x08002000 + 64*i
            overrides = fields_by_game.get(name,f'lockControls={addr},unlockControls={addr+32}')
            source += f'val FLIGHT_{name}: FlightFns by lazy {{ BASE.copy(mapGroups={i},{overrides}) }}\n'
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'records.kt'
            path.write_text(source, encoding='utf-8')
            return subprocess.run([sys.executable,'-O',str(GENERATOR),str(path)],
                                  capture_output=True,text=True)

    def assert_rejected(self, result, message):
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(message, result.stderr)
        self.assertEqual(result.stdout, '')

    def test_comment_brace_and_distinct_checks(self):
        result = self.generate('// } ignored\n /* } /* nested */ */ drawView=4096,codeCrcs=listOf(0,1,2,3,4,5,6,7,8,9,10,11)',
                               'drawView=4096,codeCrcs=listOf(0,1,2,3,4,5,6,7,8,9,10,12)')
        self.assertEqual(result.returncode,0,result.stderr)
        for label,crc in [('Emerald','0x0000000B'),('Ruby','0x0000000C'),
                          ('FireRed','0x06AB6D68'),('Ultra Violet','0x0B9D8332')]:
            row = result.stdout.split(f'{{ "{label}",',1)[1].splitlines()
            address = '0x00001000' if label in ('Emerald','Ruby') else '0x08055238'
            self.assertIn(address, row[1])
            self.assertIn(crc, row[2])

    def test_unrelated_checks_cannot_disambiguate(self):
        extra = ',codeCrcs=listOf(0,1,2,3,4,5,6,7,8,9,10,11)'
        result = self.generate('drawView=4096'+extra,'drawView=8192'+extra)
        self.assert_rejected(result, 'Ambiguous flight profiles FLIGHT_EMERALD and FLIGHT_RUBY')

    def test_relocated_required_function(self):
        result = self.generate('lockControls=4096','lockControls=8192')
        self.assert_rejected(result, 'Ambiguous flight profiles FLIGHT_EMERALD and FLIGHT_RUBY')

    def test_conflicting_thumb_alias(self):
        result = self.generate('drawView=0x08001001,codeCrcs=listOf(0,1,2,3,4,5,6,7,8,9,10,11)')
        self.assert_rejected(result, 'conflicting CRCs at 0x08001000')

    def test_missing_crc(self):
        result = self.generate(count=10)
        self.assert_rejected(result, '11 function addresses but 10 CRCs')

    def test_capacity_includes_extra_checks(self):
        extra = (',riderTemplate=100,riderGfx=200,drawView=300,birdPalette=400,followerRemove=500,'
                 'codeCrcs=listOf(0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15)')
        self.assert_rejected(self.generate(firered=extra), '18 CRC checks exceed the limit of 17')
