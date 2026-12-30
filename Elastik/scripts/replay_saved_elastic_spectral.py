#!/usr/bin/env python3
"""Replay ELA029 native probes against the archived original-i386 result digests.

This check needs Python's standard library and the compiled native probe.
It does not load or execute the original binary. New reference cases still
require the supplied original installer and the original comparison scripts.
"""

import argparse
import hashlib
import json
import math
import struct
from pathlib import Path

from native_probe import NativeProbe

ROOT = Path(__file__).resolve().parents[1]
REPORT_HASHES = {
    'elastic-spectral-host.json': '31d973f8dfba753cbb8d99f78e3cf2029e60e93eb136eab69d180a86d6b1622c',
    'elastic-spectral-validation-host.json': '89b6f76c96a0fa92b820560964caa840e44af1341b08a2917970e2ae447f6c18',
}
ORIGINAL_SHA = '5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920'


def load_reference(name):
    path = ROOT / 'evidence' / 'ELA029' / name
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != REPORT_HASHES[name]:
        raise ValueError(f'The archived ELA029 reference report changed: {path}')
    return json.loads(data)


def signal(block, channel, first, count, window):
    # Kept identical to the ELA029 original-machine-code comparison fixture.
    if block < 2 or block == 11:
        values = [0.0] * count
    elif block < 7:
        values = [0.3 * math.sin((i + channel * 0.125) * 2 * math.pi * 3 / (window * 2)) +
                  0.1 * math.cos((i + channel) * 2 * math.pi * 29 / (window * 2)) for i in range(first, first + count)]
    elif block == 7:
        values = [0.75 if i % 127 == channel else 0.0 for i in range(first, first + count)]
    else:
        values = [((i * 73 + channel * 1009) % 32768 - 16384) / 32768 for i in range(first, first + count)]
    return struct.pack('<' + 'f' * count, *values)


def core_fixture(case):
    window, in_hop, out_hop, channels, blocks = (case[key] for key in ('window', 'input_hop', 'output_hop', 'channels', 'blocks'))
    data = bytearray(struct.pack('<5i', window, in_hop, out_hop, channels, blocks))
    first = 0
    for block in range(blocks):
        restart = block == 10
        if restart:
            first = 0
        data.extend(struct.pack('<i', restart))
        for channel in range(channels):
            data.extend(signal(block, channel, first, in_hop, window))
        first += in_hop
    return bytes(data)


def snapshot_bytes(window, channels):
    # ELA029 probe wire format: four scalar words, 22 words/window in shared
    # arrays and seven words/window/channel. This describes serialization.
    return 4 * (4 + (22 + channels * 7) * window)


def endpoint_fixtures():
    # The first response includes the probe's 13 rejection checks, state
    # preservation and the +/-32/signed-zero PCM endpoint in a 16-frame plan.
    yield struct.pack('<5i', 0, 0, 0, 0, 0), 12 + snapshot_bytes(16, 2) + 16 * 4
    for window, in_hop, out_hop, channels in ((64, 16, 32, 4), (64, 64, 2, 1), (64, 1, 32, 1), (64, 17, 23, 2)):
        data = bytearray(struct.pack('<5i', window, in_hop, out_hop, channels, 4))
        for block in range(4):
            data.extend(struct.pack('<i', 0))
            for channel in range(channels):
                values = [float(((index + block * in_hop + channel) % 17) - 8) * 0.125 for index in range(in_hop)]
                data.extend(struct.pack('<' + 'f' * in_hop, *values))
        yield bytes(data), snapshot_bytes(window, channels) * 5 + out_hop * channels * 4 * 4


def replay(probe, prefix, platform):
    reference = load_reference('elastic-spectral-host.json')
    validation = load_reference('elastic-spectral-validation-host.json')
    if reference['original_i386_sha256'] != ORIGINAL_SHA:
        raise ValueError('Unexpected reference origin')
    native = NativeProbe(prefix + [str(probe.resolve(strict=True))], persistent=False, timeout_seconds=60)
    cases = []
    try:
        for index, case in enumerate(reference['cases']):
            result = native.run(core_fixture(case), case['compared_bytes'])
            digest = hashlib.sha256(result.stdout).hexdigest()
            if result.returncode or len(result.stdout) != case['compared_bytes'] or digest != case['sha256']:
                raise ValueError(f'Archived core case {index} failed: exit={result.returncode}, '
                                 f'bytes={len(result.stdout)}, sha256={digest}, stderr={result.stderr!r}')
            cases.append({'case': index, 'window': case['window'], 'channels': case['channels'],
                          'compared_bytes': len(result.stdout), 'sha256': digest})
            print(f'Archived core case {index + 1}/{len(reference["cases"])} matches', flush=True)
        checked = hashlib.sha256()
        checked_bytes = 0
        for index, (fixture, expected_bytes) in enumerate(endpoint_fixtures()):
            result = native.run(fixture, expected_bytes)
            if result.returncode or len(result.stdout) != expected_bytes:
                raise ValueError(f'Archived validation response {index} failed: {result.returncode}, {result.stderr!r}')
            checked.update(result.stdout)
            checked_bytes += len(result.stdout)
        if checked_bytes != validation['compared_bytes'] or checked.hexdigest() != validation['sha256']:
            raise ValueError('The archived rejection/endpoint comparison failed')
    finally:
        native.close()
    return {
        'checkpoint': 'ELA030', 'platform': platform,
        'verification': 'native replay of archived ELA029 original-i386 result digests',
        'original_i386_sha256': ORIGINAL_SHA, 'original_i386_executed_in_this_run': False,
        'reference_report_sha256': REPORT_HASHES,
        'core_sequences': len(cases), 'core_output_pcm_values': reference['output_pcm_values'],
        'core_compared_bytes': sum(case['compared_bytes'] for case in cases),
        'additional_endpoint_sequences': validation['additional_endpoint_sequences'],
        'rejected_input_checks': validation['rejected_input_checks'],
        'validation_compared_bytes': checked_bytes, 'validation_sha256': checked.hexdigest(),
        'audio_unit_built': False, 'cases': cases,
    }


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('probe', type=Path)
    parser.add_argument('--runner-prefix', action='append', default=[])
    parser.add_argument('--platform', required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    report = replay(args.probe, args.runner_prefix, args.platform)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: value for key, value in report.items() if key != 'cases'}))
