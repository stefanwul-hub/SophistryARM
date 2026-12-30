#!/usr/bin/env python3
"""Compare resolved sample plans and their prepared cache keys, including legacy Unicode paths."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from compare_original_program_sample_transform import TransformOracle,fixture,archive,make_wave
from compare_original_render_cache_key import KeyOracle,config
from legacy_image import SHA
from native_probe import NativeProbe


def compare(binary,probe):
    native=NativeProbe([str(probe.resolve())],timeout_seconds=60)
    results=[]
    names=('abc120source.WAV','abc140įabc120.WAV','abc140Įabc120.WAV','abc131.125įxxx121.75.WAV','Été-abc95.75.WAV','音源cTempo138.7.WAV')
    for index,name in enumerate(names):
        path='/Kit/'+name;original=TransformOracle(binary)
        model=fixture(path,'120',0,7,-2,1,1.0);raw=original.write_archive(model.objects)
        expected=original.run(raw,44100,1023)
        values=struct.unpack('<BBddffffiiii',expected)
        key=KeyOracle(binary);key.start()
        encoded=key.query(config(path=path,target_tempo=values[4],file_tempo=values[2],algorithm=values[9],mode=values[8],semitones=7,cents=-2))
        expected+=encoded[:4]+encoded[12:]
        bank=archive([('Kit',b'',{'length':0x8000000000000001}),(name,make_wave(44100,1023),{'parent':1})],layout=index%2)
        wire=struct.pack('<3I',len(raw),len(bank),6|(index%2))+raw+bank
        actual=native.run(wire,len(expected))
        if actual.returncode or actual.stdout!=expected:
            raise ValueError(f'Prepared key {name}: exit {actual.returncode}, expected {expected!r}, got {actual.stdout!r}, {actual.stderr!r}')
        results.append({'name':name,'file_tempo':values[2],'queries':1,'compared_bytes':len(expected),'sha256':hashlib.sha256(expected).hexdigest()})
        print(f'prepared sample key {index}: matches, source tempo {values[2]}',flush=True)
    native.close()
    return {'checkpoint':'ELA033','platform':'linux-x86_64','original_i386_sha256':SHA,'sequences':len(results),
            'native_GNFA_WAVE_source_open_and_key_preparation_connected':True,
            'original_file_tempo_scanner_and_job_plan_and_key_builder_executed':True,'compared_bytes':sum(r['compared_bytes'] for r in results),'cases':results}

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('original',type=Path);p.add_argument('probe',type=Path);p.add_argument('--output',type=Path,required=True)
    a=p.parse_args();r=compare(a.original,a.probe);a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(r,indent=2,ensure_ascii=False)+'\n')
