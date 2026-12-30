#!/usr/bin/env python3
"""Replay archived i386 mapping transitions using only Python's standard library."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from mapping_sample_fixtures import wire
from native_probe import NativeProbe


def replay(reference, probe, prefix, platform):
    report = json.loads(reference.read_text())
    assert report['checkpoint'] == 'ELA034'
    assert report['original_mapping_update_waiting_and_ready_handler_and_file_replacement_executed']
    assert report['original_i386_sha256'] == '5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920'
    native = NativeProbe(prefix + [str(probe.resolve())], timeout_seconds=60)
    results = []
    for index, case in enumerate(report['cases']):
        actual = native.run(wire(case['commands']), case['compared_bytes'])
        digest = hashlib.sha256(actual.stdout).hexdigest()
        if actual.returncode or len(actual.stdout) != case['compared_bytes'] or digest != case['sha256']:
            raise ValueError(f'Mapping replay {index}: exit {actual.returncode}, bytes {len(actual.stdout)}, '
                             f'SHA {digest}, {actual.stderr!r}')
        results.append({'case': index, 'sha256': digest})
    checked = native.run(struct.pack('<i', 0), 8)
    assert checked.returncode == 0 and struct.unpack('<2i', checked.stdout) == (12, 1)
    native.close()
    return {'checkpoint': 'ELA034', 'platform': platform, 'original_i386_executed_in_this_run': False,
            'reference_report_sha256': hashlib.sha256(reference.read_bytes()).hexdigest(),
            'sequences': len(results), 'transitions': report['transitions'], 'events': report['events'],
            'compared_bytes': report['compared_bytes'], 'native_validation_checks': 12, 'cases': results}


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__); p.add_argument('reference', type=Path); p.add_argument('probe', type=Path)
    p.add_argument('--runner-prefix', action='append', default=[]); p.add_argument('--platform', required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args(); result = replay(a.reference, a.probe, a.runner_prefix, a.platform)
    a.output.parent.mkdir(parents=True, exist_ok=True); a.output.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps({k: result[k] for k in ('sequences', 'transitions', 'events', 'compared_bytes')}))
