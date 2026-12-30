#!/usr/bin/env python3
"""Replay the saved ELA031/ELA032 i386 streaming results without the original image."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from elastic_stream_fixtures import wire
from native_probe import NativeProbe


def replay(reference, probe, prefix, platform):
    report = json.loads(reference.read_text())
    if report['checkpoint'] not in {'ELA031', 'ELA032'} or report['original_i386_sha256'] != '5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920':
        raise ValueError('Expected an ELA031 original streaming report')
    native = NativeProbe(prefix + [str(probe.resolve())], timeout_seconds=120)
    results = []
    for index, case in enumerate(report['cases']):
        result = native.run(wire(case), case['compared_bytes'])
        digest = hashlib.sha256(result.stdout).hexdigest()
        if result.returncode or len(result.stdout) != case['compared_bytes'] or digest != case['sha256']:
            raise ValueError(f'Stream replay {index} failed: exit {result.returncode}, bytes {len(result.stdout)}, SHA {digest}, {result.stderr!r}')
        results.append({'case': index, 'sha256': digest, 'compared_bytes': len(result.stdout)})
        print(f'Stream case {index}: matches archived i386 result', flush=True)
    result = native.run(struct.pack('<4i', 0, 0, 0, 0), 8)
    assert result.returncode == 0 and struct.unpack('<2i', result.stdout) == (19, 19)
    native.close()
    return {'checkpoint': report['checkpoint'], 'platform': platform, 'original_i386_executed_in_this_run': False,
            'reference_report_sha256': hashlib.sha256(reference.read_bytes()).hexdigest(),
            'sequences': len(results), 'compared_bytes': sum(case['compared_bytes'] for case in results),
            'native_validation_checks': 19, 'cases': results}


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('reference', type=Path); p.add_argument('probe', type=Path)
    p.add_argument('--runner-prefix', action='append', default=[]); p.add_argument('--platform', required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args(); result = replay(a.reference, a.probe, a.runner_prefix, a.platform)
    a.output.parent.mkdir(parents=True, exist_ok=True); a.output.write_text(json.dumps(result, indent=2) + '\n')
