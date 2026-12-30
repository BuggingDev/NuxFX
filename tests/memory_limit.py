#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of the memory size After Effects is told: aegnux_memory_size (common.sh) and scripts/tools/memory_size.c."""
import os
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASK = '''
import ctypes, os
info = (ctypes.c_ulong * 32)()
libc = ctypes.CDLL(None)
libc.sysinfo(info)
unit = ctypes.cast(ctypes.byref(info, 104), ctypes.POINTER(ctypes.c_uint))[0]
libc.fopen.restype = ctypes.c_void_p
libc.fopen.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
libc.fgets.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_void_p]
f = libc.fopen(b'/proc/meminfo', b'r')
line = ctypes.create_string_buffer(200)
lines = []
while libc.fgets(line, 200, f):
    lines.append(line.value.decode())
mem = {s.split(':')[0]: int(s.split()[1]) for s in lines}
libc.sysconf.restype = ctypes.c_long
print(info[4] * unit >> 20, libc.sysconf(os.sysconf_names['SC_PHYS_PAGES']) * 4096 >> 20, mem['MemTotal'] >> 10,
      mem['MemAvailable'] >> 10, len(lines), libc.sysconf(os.sysconf_names['SC_PAGESIZE']))
'''


def size(total, available, chosen='', reserved=None):
    with tempfile.TemporaryDirectory() as d:
        with open(d + '/meminfo', 'w') as f:
            f.write('MemTotal: %d kB\nMemAvailable: %d kB\n' % (total * 1024, available * 1024))
        if reserved is not None:
            os.makedirs(d + '/Adobe/dynamiclinkmanager/27.0')
            with open(d + '/Adobe/dynamiclinkmanager/27.0/memorybalancer27.xml', 'w') as f:
                f.write("<key>a</key>\n<int type='unsigned' size='64'>5</int>\n<key>memorytouseforotherapplications</key>\n"
                        "<int type='unsigned' size='64'>%d</int>\n<key>b</key>\n<int size='64'>7</int>\n" % reserved)
        script = ('. "$0/scripts/common.sh"; aegnux_ae_version() { echo 27.0; }\n'
                  'aegnux_ae_roaming() { echo "$1/Adobe/After Effects"; }\n'.replace('$1', d) +
                  'aegnux_memory_size "$1"')
        env = dict(os.environ, AEGNUX_MEMORY_MB=chosen, AEGNUX_CONFIG='/dev/null')
        return subprocess.run(['bash', '-c', script, ROOT, d + '/meminfo'], env=env, capture_output=True, text=True,
                              check=True).stdout.strip()


class Size(unittest.TestCase):
    def test_half_of_what_is_available(self):
        self.assertEqual(size(32000, 20000), str(10000 + 3072))

    def test_eight_gb_at_least(self):
        self.assertEqual(size(32000, 9000), str(8192 + 3072))

    def test_reserve_of_the_preferences(self):
        self.assertEqual(size(32000, 20000, reserved=6 << 30), str(10000 + 6144))

    def test_small_machine_is_told_the_truth(self):
        self.assertEqual(size(11000, 9000), '')
        self.assertEqual(size(0, 0), '')

    def test_chosen(self):
        self.assertEqual(size(32000, 20000, '12000'), str(12000 + 3072))
        self.assertEqual(size(32000, 20000, '0'), '')
        self.assertEqual(size(32000, 20000, '64000'), '')
        self.assertEqual(size(32000, 20000, 'x'), str(10000 + 3072))


class Library(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.TemporaryDirectory()
        cls.lib = os.path.join(cls.dir.name, 'memory.so')
        subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-fPIC', '-shared',
                        '-fvisibility=hidden', '-o', cls.lib, os.path.join(ROOT, 'scripts/tools/memory_size.c'), '-ldl'],
                       check=True)

    @classmethod
    def tearDownClass(cls):
        cls.dir.cleanup()

    def ask(self, **env):
        run = subprocess.run([sys.executable, '-I', '-c', ASK], env=dict(os.environ, **env), capture_output=True,
                             text=True, check=True)
        return [int(x) for x in run.stdout.split()]

    def test_reported_size(self):
        real, told = self.ask(), self.ask(LD_PRELOAD=self.lib, NUXFX_MEMORY_MB='600')
        self.assertEqual(told[:3], [600] * 3)
        self.assertLessEqual(told[3], 600)
        self.assertEqual(told[4:], real[4:])

    def test_truth_without_a_limit(self):
        real = self.ask()
        for value in ('', 'x', '12x', '99999999'):
            told = self.ask(LD_PRELOAD=self.lib, NUXFX_MEMORY_MB=value)
            self.assertEqual(told[:3] + told[4:], real[:3] + real[4:], value)


if __name__ == '__main__':
    unittest.main()
