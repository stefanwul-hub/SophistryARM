#!/usr/bin/env python3
"""Verify native thread centers, persistent workers and concurrent job control."""
import argparse,json,subprocess
from pathlib import Path
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('probe',type=Path);p.add_argument('--runner-prefix',action='append',default=[])
    p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    r=subprocess.run(a.runner_prefix+[str(a.probe.resolve())],capture_output=True,timeout=60)
    if r.returncode:raise ValueError(f'Worker runtime exit {r.returncode}, stdout={r.stdout!r}, stderr={r.stderr!r}')
    v=json.loads(r.stdout);assert v['passed']==v['total']==35 and all(c['passed'] for c in v['checks'])
    assert (v['workers'],v['concurrent_jobs'],v['completed_jobs'],v['ready_deliveries'],v['transport_deliveries'],v['worker_wakes'])==(2,2,3,3,128,131)
    assert v['local_job_deliveries']==3
    report=dict(checkpoint='ELA042',platform=a.platform,original_i386_executed_in_this_run=False,
                actual_OS_threads_and_native_registry_and_job_controller_used=True,work_callbacks_bound_and_not_actual_DSP_in_this_probe=True,
                GN_autorelease_pool_runtime_ported=False,main_wakeup_uses_condition_variable_and_explicit_owner_drain=True,
                actual_macos_main_loop_executed=False,audio_unit_built=False,**v)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({k:v[k] for k in ['passed','total','workers','completed_jobs','ready_deliveries','transport_deliveries','worker_wakes']}))
