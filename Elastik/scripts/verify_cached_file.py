#!/usr/bin/env python3
"""Check real WAVE-backed cached clients, ownership and concurrent cache pumping."""
import argparse
import json
from pathlib import Path
import subprocess

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('probe',type=Path);p.add_argument('--runner-prefix',action='append',default=[])
    p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    r=subprocess.run(a.runner_prefix+[str(a.probe.resolve())],capture_output=True,timeout=60)
    if r.returncode:raise ValueError(f'Cached file exit {r.returncode}, stdout {r.stdout!r}, stderr {r.stderr!r}')
    v=json.loads(r.stdout);assert v['passed']==v['total']==28 and all(c['passed'] for c in v['checks'])
    assert v['worker_pumps']==v['cached_reads_during_worker']==512
    report=dict(checkpoint='ELA040',platform=a.platform,original_i386_executed_in_this_run=False,
                actual_WAVE_and_native_cache_refill_executed=True,actual_native_worker_executed=True,
                actual_OS_periodic_timer_installed=False,macos_executed=False,audio_unit_built=False,**v)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps({k:v[k] for k in ['passed','total','worker_pumps','cached_reads_during_worker']}))
