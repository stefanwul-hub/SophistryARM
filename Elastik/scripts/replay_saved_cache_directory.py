#!/usr/bin/env python3
"""Replay archived i386 cache directory policy results without the original image or Unicorn."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from native_probe import NativeProbe
from render_cache_directory_fixtures import wire


def replay(reference, probe, prefix, platform):
    report = json.loads(reference.read_text())
    assert report['checkpoint'] == 'ELA038' and report['original_recursive_scan_retarget_rescan_and_recursive_manual_clear_executed']
    assert report['original_i386_sha256'] == '5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920'
    native = NativeProbe(prefix + [str(probe.resolve())], timeout_seconds=60); cases = []
    for index, case in enumerate(report['cases']):
        actual = native.run(wire(case), case['compared_bytes']); digest = hashlib.sha256(actual.stdout).hexdigest()
        if actual.returncode or len(actual.stdout) != case['compared_bytes'] or digest != case['sha256']:
            raise ValueError(f'Cache replay {index}: exit {actual.returncode}, bytes {len(actual.stdout)}, SHA {digest}, {actual.stderr!r}')
        cases.append({'case': index, 'sha256': digest})
    checked = native.run(struct.pack('<i', 0), 8)
    assert checked.returncode == 0 and struct.unpack('<2i', checked.stdout) == (8, 1)
    native.close()
    return {'checkpoint': 'ELA038', 'platform': platform, 'original_i386_executed_in_this_run': False,
            'reference_report_sha256': hashlib.sha256(reference.read_bytes()).hexdigest(),
            'sequences': len(cases), 'transitions': report['transitions'], 'events': report['events'],
            'compared_bytes': report['compared_bytes'], 'native_validation_checks': 8, 'cases': cases}


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__); p.add_argument('reference', type=Path); p.add_argument('probe', type=Path)
    p.add_argument('--runner-prefix', action='append', default=[]); p.add_argument('--platform', required=True); p.add_argument('--output', type=Path, required=True)
    a = p.parse_args(); result = replay(a.reference, a.probe, a.runner_prefix, a.platform)
    a.output.parent.mkdir(parents=True, exist_ok=True); a.output.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps({k: result[k] for k in ('sequences', 'transitions', 'events', 'compared_bytes')}))
