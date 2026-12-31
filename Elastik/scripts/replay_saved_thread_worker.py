#!/usr/bin/env python3
"""Replay archived i386 thread-map/worker-loop results using standard Python."""
import argparse,hashlib,json,struct
from pathlib import Path
from native_probe import NativeProbe
from thread_worker_fixtures import wire
def replay(reference,probe,prefix,platform):
    report=json.loads(reference.read_text());assert report['checkpoint']=='ELA042' and report['original_thread_map_and_render_worker_loop_executed']
    assert report['original_i386_sha256']=='5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920'
    native=NativeProbe(prefix+[str(probe.resolve())],timeout_seconds=60);cases=[]
    for case in report['cases']:
        r=native.run(wire(case),case['compared_bytes']);digest=hashlib.sha256(r.stdout).hexdigest()
        if r.returncode or len(r.stdout)!=case['compared_bytes'] or digest!=case['sha256']:raise ValueError(f'{case["name"]}: exit={r.returncode}, bytes={len(r.stdout)}, digest={digest}, stderr={r.stderr!r}')
        cases.append(dict(name=case['name'],sha256=digest))
    checked=native.run(struct.pack('<i',0),8);assert checked.returncode==0 and checked.stdout==struct.pack('<2i',6,1);native.close()
    return dict(checkpoint='ELA042',platform=platform,original_i386_executed_in_this_run=False,reference_report_sha256=hashlib.sha256(reference.read_bytes()).hexdigest(),
                sequences=len(cases),registry_transitions=report['registry_transitions'],events=report['events'],compared_bytes=report['compared_bytes'],native_guards=6,cases=cases)
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('reference',type=Path);p.add_argument('probe',type=Path);p.add_argument('--runner-prefix',action='append',default=[])
    p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args();r=replay(a.reference,a.probe,a.runner_prefix,a.platform)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(r,indent=2)+'\n');print(json.dumps({k:r[k] for k in ['sequences','registry_transitions','events','compared_bytes']}))
