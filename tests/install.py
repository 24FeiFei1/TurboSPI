#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Run against temporary files, without privileges or display hardware."""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
import manage as m


class Install(unittest.TestCase):
    def test_platform(self):
        valid = ['Raspberry Pi 5 Model B Rev 1.1', 'aarch64',
                 ('debian', '13', 'arm64'), '6.18.65+rpt-rpi-2712']
        m.board(*valid)
        for index, value in enumerate(['Raspberry Pi 4', 'armv7l',
                                       ('debian', '13', 'armhf'), '6.12.1-v8+']):
            args = valid.copy()
            args[index] = value
            with self.assertRaises(RuntimeError):
                m.board(*args)

    def test_display(self):
        with tempfile.TemporaryDirectory() as d, patch.object(m, 'DT', Path(d)), \
                patch.object(m, 'SPI', Path(d) / 'spi'), \
                patch.object(m, 'SYS', Path(d)):
            (m.DT / 'aliases').mkdir()
            (m.DT / 'aliases/spi0').write_bytes(b'/spi0\0')
            bus = m.DT / 'spi0'
            bus.mkdir()
            (bus / 'compatible').write_bytes(b'snps,dw-apb-ssi\0')
            (bus / 'dmas').touch()
            (bus / 'status').write_bytes(b'disabled\0')
            self.assertFalse(m.display())
            (bus / 'status').write_bytes(b'okay\0')
            with self.assertRaises(RuntimeError):
                m.display()

    def test_migrate_timer(self):
        with tempfile.TemporaryDirectory() as d, patch.object(m, 'UNITS', Path(d)), \
                patch.object(m, 'ctl') as ctl, patch.object(m, 'run') as run, \
                patch.object(m.subprocess, 'run'):
            old = m.UNITS / m.LEGACY
            old.write_bytes(b'old timer')
            wants = m.UNITS / 'timers.target.wants'
            wants.mkdir()
            (wants / m.LEGACY).symlink_to(old)
            changes = {m.UNITS / m.SERVICE: (b'new service', 0o644), old: None}
            run.side_effect = RuntimeError('bad unit')
            with self.assertRaises(RuntimeError):
                m.transaction(changes, False)
            self.assertEqual(old.read_bytes(), b'old timer')
            ctl.assert_called_with('enable', m.LEGACY)
            run.side_effect = None
            m.transaction(changes, False)
            ctl.assert_any_call('disable', '--now', m.LEGACY)
            ctl.assert_any_call('enable', m.SERVICE)
            self.assertFalse(old.exists())

    def test_transaction(self):
        with tempfile.TemporaryDirectory() as d, patch.object(m, 'UNITS', Path(d)), \
                patch.object(m, 'ctl') as ctl, patch.object(m, 'run') as run, \
                patch.object(m.subprocess, 'run'):
            first = m.UNITS / m.SERVICE
            second = m.UNITS / 'activate'
            files = {first: (b'timer', 0o644), second: (b'script', 0o755)}
            run.side_effect = RuntimeError('verify failure')
            with self.assertRaises(RuntimeError):
                m.transaction(files, False)
            self.assertFalse(first.exists() or second.exists())
            run.side_effect = None
            m.transaction(files, False)
            self.assertEqual(second.stat().st_mode & 0o777, 0o755)
            wants = m.UNITS / 'multi-user.target.wants'
            wants.mkdir()
            (wants / m.SERVICE).symlink_to(first)
            run.side_effect = RuntimeError('failed upgrade')
            with self.assertRaises(RuntimeError):
                m.transaction({first: (b'bad', 0o644)}, False)
            self.assertEqual(first.read_bytes(), b'timer')
            ctl.assert_called_with('enable', m.SERVICE)
            ctl.side_effect = [None, RuntimeError('reload failed'), None, None]
            with self.assertRaises(RuntimeError):
                m.transaction(dict.fromkeys(files), True)
            self.assertEqual(second.read_bytes(), b'script')
            ctl.side_effect = None
            m.transaction(dict.fromkeys(files), True)
            self.assertFalse(first.exists() or second.exists())


if __name__ == '__main__':
    unittest.main()
