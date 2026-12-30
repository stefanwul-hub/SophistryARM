#!/usr/bin/env python3
"""Compare PCM and complete streaming state with the pitch-quantizing setter."""
import argparse
import json
from pathlib import Path
import compare_original_elastic_stream as stream


def cases():
    yield from ((512,2,44100.0,0,1.0,1.4983070764541626,3),
                (512,2,48000.0,1,1.3333333730697632,1.0,2),
                (511,2,44100.0,2,0.73,1.25,3),
                (512,1,44100.0,0,0.731,0.25,1),
                (512,2,44100.0,0,0.61,4.0,3),
                (512,2,44100.0,0,0.1,1.0,2),
                (512,2,44100.0,0,10.0,1.0,3),
                (257,1,22050.0,1,1.0,0.75,3))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('original',type=Path);p.add_argument('probe',type=Path);p.add_argument('--output',type=Path,required=True)
    p.add_argument('--arm64-probe',type=Path);p.add_argument('--qemu',type=Path);p.add_argument('--arm64-output',type=Path)
    p.add_argument('--sanitized-probe',type=Path);p.add_argument('--sanitized-output',type=Path)
    a=p.parse_args();additional=[]
    if a.arm64_probe:
        if not a.qemu or not a.arm64_output:p.error('--qemu and --arm64-output required')
        additional.append(('aarch64-linux-qemu',[str(a.qemu.resolve()),str(a.arm64_probe.resolve())],a.arm64_output))
    if a.sanitized_probe:
        if not a.sanitized_output:p.error('--sanitized-output required')
        additional.append(('linux-x86_64-asan-ubsan',[str(a.sanitized_probe.resolve())],a.sanitized_output))
    stream.cases=cases
    result=stream.compare(a.original,a.probe,[],'linux-x86_64',additional_probes=additional,preserve_stretch=True)
    result['checkpoint']='ELA032'
    for name,destination in [('linux-x86_64',a.output)]+[(n,d) for n,_,d in additional]:
        destination.parent.mkdir(parents=True,exist_ok=True)
        destination.write_text(json.dumps(dict(result,platform=name),indent=2)+'\n')
