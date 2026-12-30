#!/usr/bin/env python3
"""Run physical WAVE-cache restart/clear checks, without the original binary."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('probe',type=Path);p.add_argument('--runner-prefix',action='append',default=[])
    p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    r=subprocess.run(a.runner_prefix+[str(a.probe.resolve())],capture_output=True,timeout=60)
    if r.returncode:raise ValueError(f'physical restart: exit {r.returncode}, stdout {r.stdout!r}, stderr {r.stderr!r}')
    v=json.loads(r.stdout);assert v['passed']==v['total']==20 and all(c['passed'] for c in v['checks'])
    # The first native process exits before the second starts. Only the files
    # in the isolated temporary directory can carry the render across.
    with tempfile.TemporaryDirectory(prefix='elastik-process-restart-') as directory:
        phases=[]
        for phase in ['--write','--read']:
            result=subprocess.run(a.runner_prefix+[str(a.probe.resolve()),phase,directory],capture_output=True,timeout=60)
            if result.returncode:raise ValueError(f'{phase}: exit {result.returncode}, stdout {result.stdout!r}, stderr {result.stderr!r}')
            phases.append(json.loads(result.stdout))
        assert phases==[{'written_files':2},{'indexed_files':2,'pcm_matches':True,'accounted_bytes':344}],phases
    report=dict(checkpoint='ELA038',platform=a.platform,original_i386_executed_in_this_run=False,
                actual_filesystem_write_reopen_recursive_scan_manual_clear_and_directory_switch_executed=True,
                native_backend='metadata-free WAVE, .wav/.wave extensions, symbolic-link children omitted',
                separate_process_write_and_reopen_verified=True,separate_process_phases=phases,
                original_GN_sound_file_recognition_preferences_event_loop_and_concurrency_ported=False,
                macos_executed=False,audio_unit_built=False,**v)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(dict(passed=v['passed'],total=v['total'],platform=a.platform)))
