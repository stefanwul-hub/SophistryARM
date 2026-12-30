#!/usr/bin/env python3
"""Compare initial streaming state at every original sample-rate threshold."""
import argparse
import hashlib
import json
import struct
from pathlib import Path

from compare_original_elastic_stream import StreamOracle
from legacy_image import SHA
from native_probe import NativeProbe


def compare(binary, probes):
    oracle = StreamOracle(binary)
    results = []
    for rate in (31999.0, 32000.0, 63999.0, 64000.0, 127999.0, 128000.0, 255999.0, 256000.0):
        for mode in (0, 1, 2):
            original = oracle.configure(512, 1, rate, mode, 1.65, 1.0)
            wire = struct.pack('<4i3fi', 512, 1, mode, 0, rate, 1.65, 1.0, 0)
            for name, command in probes:
                native = NativeProbe(command, timeout_seconds=120)
                result = native.run(wire, len(original))
                if result.returncode or result.stdout != original:
                    raise ValueError(f'Configuration {rate}/{mode}, {name}: exit {result.returncode}, {result.stderr!r}')
                native.close()
            results.append({'rate': rate, 'quality_mode': mode, 'window': oracle.window,
                            'compared_bytes': len(original), 'sha256': hashlib.sha256(original).hexdigest()})
            print(f'{rate}, mode {mode}, window {oracle.window}: match', flush=True)
    return {'checkpoint': 'ELA031', 'original_i386_sha256': SHA, 'platforms': [name for name, _ in probes],
            'configuration_only': True, 'sequences': len(results),
            'compared_bytes': sum(case['compared_bytes'] for case in results), 'cases': results}


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('original', type=Path); p.add_argument('probe', type=Path)
    p.add_argument('--arm64-probe', type=Path); p.add_argument('--qemu', type=Path)
    p.add_argument('--sanitized-probe', type=Path); p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    probes = [('linux-x86_64', [str(a.probe.resolve())])]
    if a.arm64_probe:
        if not a.qemu: p.error('--qemu is required with --arm64-probe')
        probes.append(('aarch64-linux-qemu', [str(a.qemu.resolve()), str(a.arm64_probe.resolve())]))
    if a.sanitized_probe: probes.append(('linux-x86_64-asan-ubsan', [str(a.sanitized_probe.resolve())]))
    result = compare(a.original, probes)
    a.output.parent.mkdir(parents=True, exist_ok=True); a.output.write_text(json.dumps(result, indent=2) + '\n')
