#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of scripts/ae_audio.py: the string format of After Effects' preferences and which latencies are replaced."""
import json
import os
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import ae_audio  # noqa: E402

HEAD = b'# Text File Version 1.1\r\n["Audio Settings Preference Section"]\r\n' \
       b'\t"Audio Device Class ID" = "1835885856"\r\n'
TAIL = b'\r\n\t"unused_variable" = 00\r\n\r\n["Other"]\r\n\t"Audio Hardware IO Settings" = "keep"\r\n'


def prefs(value):
    return HEAD + b'\t"Audio Hardware IO Settings" = ' + value + TAIL


def stored(text):
    assert text.startswith(HEAD) and text.endswith(TAIL)
    return json.loads(ae_audio.decode(text[len(HEAD):-len(TAIL)].split(b' = ', 1)[1]))


def latency(text):
    return [c[ae_audio.LATENCY] for c in stored(text)['abe.io.audio.classes'] if ae_audio.LATENCY in c]


class Audio(unittest.TestCase):
    def test_after_effects_own_lines(self):
        raw = b'"{"22"abe.io.audio.mme.inputdevicename"22":"22"System Default -"\\\r\n\t\t" Speakers"22\\\r\n\t\t"}"'
        self.assertEqual(ae_audio.decode(raw), b'{"abe.io.audio.mme.inputdevicename":"System Default - Speakers"}')

    def test_round_trip(self):
        data = '{"a":"","b":"Kulaklık (Çıkış)","c":[1,2]}'.encode() * 5
        self.assertEqual(ae_audio.decode(ae_audio.encode(data, b'\r\n')), data)

    def test_empty_setting(self):
        new = ae_audio.change(prefs(b'""'), 30)
        self.assertEqual(latency(new), [30])
        self.assertIsNone(ae_audio.change(new, 30))

    def test_default_replaced_and_rest_kept(self):
        setup = json.loads(json.dumps(ae_audio.DEFAULT))
        setup['abe.io.audio.classes'][0]['abe.io.audio.mme.outputdevicename'] = 'Kulaklık'
        old = prefs(ae_audio.encode(json.dumps(setup).encode(), b'\r\n'))
        new = stored(ae_audio.change(old, 30))
        setup['abe.io.audio.classes'][0][ae_audio.LATENCY] = 30
        self.assertEqual(new, setup)

    def test_chosen_latency_stays(self):
        chosen = ae_audio.change(prefs(b'""'), 80)
        self.assertIsNone(ae_audio.change(chosen, 30))
        self.assertEqual(latency(ae_audio.change(chosen, 30, True)), [30])

    def test_nothing_to_set(self):
        self.assertIsNone(ae_audio.change(b'["Other"]\r\n', 30))
        self.assertIsNone(ae_audio.change(HEAD + TAIL, 30))

    def test_broken_setting_left_alone(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 'p.txt')
            for value in (b'"{broken"', b'zz', b'"[1]"'):
                with open(path, 'wb') as f:
                    f.write(prefs(value))
                run = subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'scripts/ae_audio.py'), path, '30'],
                                     capture_output=True, text=True)
                self.assertEqual(run.returncode, 1, value)
                self.assertIn('left alone', run.stderr)
                with open(path, 'rb') as f:
                    self.assertEqual(f.read(), prefs(value))
            self.assertEqual(os.listdir(d), ['p.txt'])


if __name__ == '__main__':
    unittest.main()
