#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
"""Sets the latency of After Effects' sound output (Preferences > Audio > Latency).

    ae_audio.py PREFS_FILE MS [force]

PREFS_FILE is "Adobe After Effects <version> Prefs-indep-general.txt". After Effects plays through MME, whose default
is 200 ms: sound goes on for that long after a preview stops. Only that default is replaced, a latency the user chose
stays, unless "force" is given. Prints what changed. A file without the audio section is left alone.
"""
import json
import os
import re
import sys
import tempfile

SECTION = b'["Audio Settings Preference Section"]'
KEY = b'"Audio Hardware IO Settings"'
MME = 1835885856
LATENCY = 'abe.io.audio.mme.latency'
AE_DEFAULT = 200
OUTPUT = 'System Default - Speakers (PulseAudio Output)'
DEFAULT = {
    'abe.io.audio.classes': [{
        'abe.io.audio.class.default': True, 'abe.io.audio.class.id': MME,
        'abe.io.audio.mme.inputdevicename': OUTPUT,
        'abe.io.audio.mme.inputdeviceuid': '11111111-1111-1111-1111-11111111',
        LATENCY: AE_DEFAULT, 'abe.io.audio.mme.masterdevice': False,
        'abe.io.audio.mme.outputdevicename': OUTPUT,
        'abe.io.audio.mme.outputdeviceuid': '11111111-1111-1111-1111-11111111',
        'abe.io.audio.mme.samplerate': 48000}],
    'abe.io.audio.outputonly': True,
    'abe.io.audio.userdata': {
        'abe.io.audio.DefaultDeviceClassID': {'type': 'std::uint32_t', 'value': MME},
        'abe.io.audio.UseDocumentSamplerate': {'type': 'bool', 'value': False}}}


def decode(raw):
    """The bytes of a preference string: text in quotes, other bytes as hex between them, lines joined by \\."""
    out, pos = bytearray(), 0
    for m in re.finditer(rb'"([^"]*)"|([0-9A-Fa-f]+)|[\s\\]+', raw):
        if m.start() != pos:
            raise ValueError('unknown text in the preference')
        pos = m.end()
        if m[1] is not None:
            out += m[1]
        elif m[2]:
            out += bytes.fromhex(m[2].decode())
    if pos != len(raw):
        raise ValueError('unknown text in the preference')
    return bytes(out)


def encode(data, eol):
    """The same string as After Effects writes it, in lines of about 80 characters."""
    lines = []
    for at in range(0, len(data), 48):
        part = re.sub(rb'[^ !#-~]+', lambda m: b'"' + m[0].hex().upper().encode() + b'"', data[at:at + 48])
        lines.append(b'"' + part + b'"')
    return (b'\\' + eol + b'\t\t').join(lines)


def change(text, ms, force=False):
    """The file with the latency set, or None when nothing has to change."""
    eol = b'\r\n' if b'\r\n' in text else b'\n'
    start = text.find(SECTION)
    if start < 0:
        return None
    start += len(SECTION)
    end = re.compile(rb'^\[', re.M).search(text, start)
    end = end.start() if end else len(text)
    m = re.compile(rb'^\t' + KEY + rb' = ((?:[^\r\n]*\\\r?\n)*[^\r\n]*)', re.M).search(text, start, end)
    if not m:
        return None
    old = decode(m[1])
    setup = json.loads(old) if old else DEFAULT
    if old:
        found = [c.get(LATENCY) for c in setup['abe.io.audio.classes'] if LATENCY in c]
        if not found or found[0] == ms or not (force or found[0] == AE_DEFAULT):
            return None
    value = encode(json.dumps(with_latency(setup, ms), separators=(',', ':'), ensure_ascii=False).encode(), eol)
    return text[:m.start(1)] + value + text[m.end(1):]


def with_latency(setup, ms):
    setup = json.loads(json.dumps(setup))
    for c in setup['abe.io.audio.classes']:
        if LATENCY in c:
            c[LATENCY] = ms
    return setup


def main():
    path, ms = sys.argv[1], int(sys.argv[2])
    with open(path, 'rb') as f:
        text = f.read()
    new = change(text, ms, 'force' in sys.argv[3:])
    if new is None:
        return
    fd, tmp = tempfile.mkstemp(dir=os.path.dirname(path) or '.')
    try:
        with os.fdopen(fd, 'wb') as f:
            f.write(new)
        os.chmod(tmp, os.stat(path).st_mode & 0o777)
        os.replace(tmp, path)
    except BaseException:
        os.unlink(tmp)
        raise
    print('After Effects sound latency set to %d ms' % ms)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as e:
        sys.exit('ae_audio.py: sound latency left alone: %s' % e)
