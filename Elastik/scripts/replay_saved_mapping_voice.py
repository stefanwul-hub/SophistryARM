#!/usr/bin/env python3
"""Replay archived i386 live-file voice outputs through native mapping clients."""
import argparse,hashlib,json
from pathlib import Path
from mapping_voice_fixtures import wire
from native_probe import NativeProbe
def replay(reference,probe,prefix,platform):
    report=json.loads(reference.read_text());assert report['checkpoint']=='ELA041' and report['original_voice_and_chunk_renderers_executed']
    assert report['original_i386_sha256']=='5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920'
    native=NativeProbe(prefix+[str(probe.resolve())],timeout_seconds=60);cases=[]
    for case in report['cases']:
        r=native.run(wire(case),case['compared_bytes']);digest=hashlib.sha256(r.stdout).hexdigest()
        if r.returncode or len(r.stdout)!=case['compared_bytes'] or digest!=case['sha256']:raise ValueError(f'{case["name"]}: exit={r.returncode}, bytes={len(r.stdout)}, digest={digest}, stderr={r.stderr!r}')
        cases.append(dict(name=case['name'],sha256=digest))
    native.close()
    return dict(checkpoint='ELA041',platform=platform,original_i386_executed_in_this_run=False,reference_report_sha256=hashlib.sha256(reference.read_bytes()).hexdigest(),
                sequences=len(cases),render_calls=report['render_calls'],replacements=report['replacements'],provider_calls=report['provider_calls'],
                padded_provider_calls=report['padded_provider_calls'],blocked_render_calls=report['blocked_render_calls'],compared_bytes=report['compared_bytes'],cases=cases)
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('reference',type=Path);p.add_argument('probe',type=Path);p.add_argument('--runner-prefix',action='append',default=[])
    p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args();r=replay(a.reference,a.probe,a.runner_prefix,a.platform)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(r,indent=2)+'\n');print(json.dumps({k:r[k] for k in ['sequences','render_calls','replacements','compared_bytes']}))
