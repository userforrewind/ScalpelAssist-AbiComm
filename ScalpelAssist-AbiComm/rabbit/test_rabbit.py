"""Python, Arma 3 x64 SQF runtime: descriptor and payload generation tests."""

import struct
import re
import unittest

import descriptor_selection
import payloads


BASE = 0x140000000
ORIGINAL = BASE + 0x2e4e80
ADDR = 0x10000002000


class DescriptorTests(unittest.TestCase):
    def choose(self, addresses, bad=()):
        values = {address: ORIGINAL for address in addresses}
        for address in bad:
            values[address] = 0
        return descriptor_selection.select_descriptors(
            addresses, lambda address: struct.pack('<Q', values[address]),
            lambda address: address == ORIGINAL, BASE, 0x3000000, ORIGINAL)

    def test_two(self):
        selected, _ = self.choose([ADDR + 8, ADDR])
        self.assertEqual(selected, (ADDR, ADDR + 8))

    def test_three(self):
        selected, diag = self.choose([ADDR + 16, ADDR + 8, ADDR])
        self.assertEqual(selected, (ADDR, ADDR + 8))
        self.assertEqual(sum(item['valid'] for item in diag), 3)

    def test_three_with_garbage(self):
        selected, diag = self.choose([ADDR, ADDR + 8, ADDR + 16], bad=(ADDR + 8,))
        self.assertEqual(selected, (ADDR, ADDR + 16))
        self.assertFalse(diag[1]['valid'])

    def test_one(self):
        with self.assertRaisesRegex(ValueError, 'diagnostics'):
            self.choose([ADDR])


class PayloadTests(unittest.TestCase):
    def test_all_stages(self):
        requirements = {
            'marker_storm': ('createMarkerLocal', 'setMarkerPosLocal', 'setMarkerDirLocal', 'setMarkerAlphaLocal', 'setMarkerTextLocal'),
            'sim_freeze': ('enableSimulationGlobal', 'allUnits'),
            'owner_void': ('setOwner 999', 'allUnits'),
            'serialize_bomb': ('setVariable', 'true'),
            'weather_strobe': ('setOvercast', 'setWind', 'setDate', 'setTimeMultiplier'),
            'texture_churn': ('setObjectTexture', 'nearestObjects'),
            'state_clobber': ('allVariables missionNamespace', 'setVariable'),
            'chat_flood': ('globalChat',),
            'kill_all': ('createMarkerLocal', 'enableSimulationGlobal', 'setOwner 999', 'setOvercast', 'setObjectTexture'),
            'abort': ('deleteMarkerLocal', 'enableSimulationGlobal true', 'setOwner 2', 'setObjectTexture'),
        }
        for stage, commands in requirements.items():
            with self.subTest(stage=stage):
                script, receipt = getattr(payloads, stage)('test1')
                self.assertEqual(script.count('{'), script.count('}'))
                self.assertNotIn('"', script)
                self.assertIsNone(re.search(r'\{\{[A-Z_]+\}\}', script))
                self.assertIn(receipt, script)
                self.assertLessEqual(len(script.encode('utf-8')) + 1, 0x7e0)
                for command in commands:
                    self.assertIn(command, script)
                if stage in ('marker_storm', 'abort', 'kill_all'):
                    self.assertIn('ptest1_marker_', script) if stage != 'abort' else self.assertIn('ptest1_', script)


if __name__ == '__main__':
    unittest.main()
