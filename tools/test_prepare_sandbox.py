"""Generator checks with fake assets only; no Sandbox or game execution."""
import json
from pathlib import Path
import tempfile
import unittest
import xml.etree.ElementTree as ET
from prepare_sandbox import prepare, sha256


class GeneratorTests(unittest.TestCase):
    def test_isolation_and_frozen_build(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            game = root / 'game'; game.mkdir()
            for name in ('HotlineMiami2.exe', 'hlm2_data_desktop.wad'):
                (game / name).write_bytes(b'fake fixture')
            dll = root / 'winmm.dll'; dll.write_bytes(b'fake mod')
            for network in (False, True):
                run = prepare(game, dll, root / 'runs', network)
                cfg = ET.parse(run / 'prepare-only.wsb').getroot()
                self.assertEqual(cfg.findtext('Networking'), 'Enable' if network else 'Disable')
                mappings = cfg.findall('MappedFolders/MappedFolder')
                self.assertEqual([x.findtext('ReadOnly') for x in mappings], ['true'] * 3 + ['false'])
                self.assertEqual(Path(mappings[1].findtext('HostFolder')), run / 'mod')
                manifest = json.loads((run / 'manifest.json').read_text())
                self.assertFalse(manifest['game_launched'])
                self.assertFalse(manifest['sandbox_launched'])
                self.assertEqual(manifest['dll_sha256'], sha256(run / 'mod/winmm.dll'))
                self.assertGreater(manifest['required_free_bytes'], 8 * 1024**3)
                self.assertEqual(len(manifest['files']), 2)
                self.assertEqual((run / 'scripts/manifest.json').read_bytes(), (run / 'manifest.json').read_bytes())
                self.assertIn("Get-FileHash", (run / 'scripts/prepare.ps1').read_text(encoding='utf-8-sig'))
            dll.write_bytes(b'changed build')
            self.assertNotEqual(sha256(dll), manifest['dll_sha256'])
            self.assertEqual(sha256(run / 'mod/winmm.dll'), manifest['dll_sha256'])

    def test_reject_missing_game(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            with self.assertRaises(ValueError):
                prepare(root, root / 'winmm.dll', root / 'runs')


if __name__ == '__main__':
    unittest.main()
