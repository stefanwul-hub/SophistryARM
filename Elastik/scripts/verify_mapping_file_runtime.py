#!/usr/bin/env python3
"""Verify native mapping clients, owned WAVE files and shared-cache voice reads."""
import argparse
import json
from pathlib import Path
import subprocess
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('probe',type=Path);p.add_argument('--runner-prefix',action='append',default=[])
    p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    r=subprocess.run(a.runner_prefix+[str(a.probe.resolve())],capture_output=True,timeout=60)
    if r.returncode:raise ValueError(f'Mapping runtime exit {r.returncode}, stdout={r.stdout!r}, stderr={r.stderr!r}')
    v=json.loads(r.stdout);assert v['passed']==v['total']==31 and all(c['passed'] for c in v['checks'])
    assert v['worker_pumps']==v['concurrent_voice_blocks']==64
    result=dict(checkpoint='ELA041',platform=a.platform,original_i386_executed_in_this_run=False,
                actual_WAVE_and_shared_native_cache_clients_used=True,registry_and_mapping_mutations_on_owner_thread=True,
                actual_native_worker_pumps_during_voice_reads=True,actual_GN_reader_close_ported=False,
                actual_OS_periodic_timer_installed=False,macos_executed=False,audio_unit_built=False,**v)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps({k:v[k] for k in ['passed','total','worker_pumps','concurrent_voice_blocks']}))
