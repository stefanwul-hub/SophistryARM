#!/usr/bin/env python3
"""Verify native worker-to-owner notification delivery and ownership."""
import argparse
import json
from pathlib import Path
import subprocess
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('probe',type=Path);p.add_argument('--runner-prefix',action='append',default=[])
    p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    r=subprocess.run(a.runner_prefix+[str(a.probe.resolve())],capture_output=True,timeout=60)
    if r.returncode:raise ValueError(f'notification threads exit {r.returncode}, stdout {r.stdout!r}, stderr {r.stderr!r}')
    v=json.loads(r.stdout);assert v['passed']==v['total']==14 and all(c['passed'] for c in v['checks'])
    assert (v['ready_deliveries'],v['changed_deliveries'],v['worker_wakes'],v['payload_releases'])==(2304,2,2304,2304)
    report=dict(checkpoint='ELA039',platform=a.platform,original_i386_executed_in_this_run=False,
                actual_native_worker_and_owner_threads_executed=True,Carbon_main_loop_and_GN_thread_registry_ported=False,
                macos_executed=False,audio_unit_built=False,**v)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps({k:v[k] for k in ['passed','total','ready_deliveries','changed_deliveries']}))
