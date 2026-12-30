#!/usr/bin/env python3
"""Replay archived real-i386 offline render results with a compiled native probe."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from native_probe import NativeProbe


def replay(reference,probe,prefix,platform,skip_empty=False):
    report=json.loads(reference.read_text())
    assert report['checkpoint']=='ELA032' and report['real_original_factory_and_classic_DSP_executed']
    assert report['original_i386_sha256']=='5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920'
    native=NativeProbe(prefix+[str(probe.resolve())],timeout_seconds=120);cases=[]
    for index,case in enumerate(report['cases']):
        if skip_empty and case['rendered_frames']==0: continue
        result=native.run(bytes.fromhex(case['wire_hex']),case['compared_bytes'])
        digest=hashlib.sha256(result.stdout).hexdigest()
        if result.returncode or len(result.stdout)!=case['compared_bytes'] or digest!=case['sha256']:
            raise ValueError(f'Offline render {index}: exit {result.returncode}, bytes {len(result.stdout)}, SHA {digest}, {result.stderr!r}')
        cases.append({'case':index,'sha256':digest,'compared_bytes':len(result.stdout)})
        print(f'Offline render {index}: matches archived i386 result',flush=True)
    checked=native.run(struct.pack('<6i',0,0,0,0,0,0),8)
    assert checked.returncode==0 and struct.unpack('<2i',checked.stdout)==(12,1)
    native.close()
    return {'checkpoint':'ELA032','platform':platform,'original_i386_executed_in_this_run':False,
            'reference_report_sha256':hashlib.sha256(reference.read_bytes()).hexdigest(),
            'sequences':len(cases),'compared_bytes':sum(c['compared_bytes'] for c in cases),'native_validation_checks':12,
            **({'skipped_empty_sequences':len(report['cases'])-len(cases),'reason':'The actual original WAVE parser refuses a metadata-free zero-frame 44-byte file; separately verified in ELA037 physical file tests.'} if skip_empty else {}),
            'cases':cases}


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('reference',type=Path);p.add_argument('probe',type=Path);p.add_argument('--runner-prefix',action='append',default=[])
    p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True)
    p.add_argument('--skip-empty',action='store_true',help='Use only nonempty reference renders for actual disk-cache integration (ELA037).')
    a=p.parse_args();report=replay(a.reference,a.probe,a.runner_prefix,a.platform,a.skip_empty)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(report,indent=2)+'\n')
