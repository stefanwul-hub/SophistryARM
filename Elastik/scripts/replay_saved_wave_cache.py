#!/usr/bin/env python3
"""Replay archived real-i386 WAVE writer or physical file results, with stdlib only."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from native_probe import NativeProbe
from wave_writer_fixtures import wire


def replay(reference, probe, prefix, platform):
    report=json.loads(reference.read_text())
    assert report['checkpoint']=='ELA037'
    assert report['original_i386_sha256']=='5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920'
    assert report.get('original_wave_writer_and_sample_conversion_executed') or report.get('original_wave_writer_parser_and_pcm_reader_executed')
    native=NativeProbe(prefix+[str(probe.resolve())],timeout_seconds=60);cases=[]
    for index,case in enumerate(report['cases']):
        result=native.run(wire(case),case['compared_bytes']);digest=hashlib.sha256(result.stdout).hexdigest()
        if result.returncode or len(result.stdout)!=case['compared_bytes'] or digest!=case['sha256']:
            raise ValueError(f'WAVE case {index}: exit {result.returncode}, bytes {len(result.stdout)}, SHA {digest}, {result.stderr!r}')
        cases.append(dict(case=index,compared_bytes=len(result.stdout),sha256=digest))
    checked=native.run(struct.pack('<i',0),8)
    assert checked.returncode==0 and struct.unpack('<2i',checked.stdout)==(report['native_validation_checks'],1)
    native.close()
    return dict(checkpoint='ELA037',platform=platform,original_i386_executed_in_this_run=False,
                reference_report_sha256=hashlib.sha256(reference.read_bytes()).hexdigest(),
                sequences=len(cases),compared_bytes=sum(c['compared_bytes'] for c in cases),
                native_validation_checks=report['native_validation_checks'],cases=cases)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('reference',type=Path);p.add_argument('probe',type=Path)
    p.add_argument('--runner-prefix',action='append',default=[]);p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True)
    a=p.parse_args();report=replay(a.reference,a.probe,a.runner_prefix,a.platform)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({k:report[k] for k in ('sequences','compared_bytes','native_validation_checks')}))
