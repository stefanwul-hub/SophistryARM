#!/usr/bin/env python3
"""Compare live mapped-file voice reads to the real i386 renderer.

File selection/control and the decoded PCM provider are bindings. Original
voice/chunk/ramp/render instructions and mapping loop-bound updates execute.
The native side uses the shared registry, two clients and actual cache refill.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from compare_original_program_voice_render import RenderOracle,fixture,VOICE,ASSET,OUTPUTS,DATA,STRIDE
from compare_original_program_voice import FILE,RIGHT_ASSET
from mapping_voice_fixtures import fixtures,wire
from native_probe import NativeProbe
from legacy_image import SHA

class MappingVoiceOracle(RenderOracle):
    def read_samples(self,*unused):
        asset,dest,channel,first,count,*times=self.arguments(9)
        assert asset==ASSET and DATA<=dest<DATA+8*STRIDE and channel in (0,1) and times==[0,0x40590000,0,0x40590000]
        first=struct.unpack('<i',struct.pack('<I',first))[0];count=struct.unpack('<i',struct.pack('<I',count))[0]
        assert first>=0 and 0<=count<1024,(first,count,self.frames)
        self.reads.append((channel,first,count));values=[]
        for i in range(first,first+count):values.append(((i*73+channel*1009+self.profile*8191)%32768-16384)/32768 if i<self.frames else 0)
        if count:self.uc.mem_write(dest,struct.pack('<'+'f'*count,*values))
        self.finish(1)
    def execute(self,raw,case):
        frames,channels,delay,attack,release,released=case['initial'];self.profile=0
        self.execute_voice(raw,(frames,0,channels,released,0,-1),b'')
        self.put(VOICE,0x38b288);self.put(VOICE+0x88,delay);self.uc.mem_write(VOICE+0x92,b'\1')
        self.memory_floats(VOICE+0xc8,0,0.25,0,0,0.75,0)
        self.memory_floats(VOICE+0xe0,*((1,0,0.125) if attack else (0,0,0)))
        self.memory_floats(VOICE+0xec,*((0,1,-0.00390625) if release else (0,0,0)))
        self.put(OUTPUTS,*(DATA+c*STRIDE+16 for c in range(channels)));mapping=self.word(VOICE+0x98)
        output=bytearray();self.renders=self.read_count=self.padded_reads=self.replacements=self.blocked=0;has_file=True;waiting=False
        for kind,a,b,c,x,y in case['ops']:
            if kind==2:
                self.frames=a;self.profile=b;self.put(FILE+0x24,a);self.put(mapping+0x8c,ASSET,RIGHT_ASSET)
                self.uc.mem_write(mapping+0xa0,b'\0');has_file=True;waiting=False;self.call(0x14af3e,mapping);self.replacements+=1
            elif kind==3:waiting=bool(a);self.uc.mem_write(mapping+0xa0,bytes([a]))
            elif kind==4:self.put(mapping+0x8c,0,0);has_file=False;waiting=False;self.uc.mem_write(mapping+0xa0,b'\0')
            elif kind==5:self.uc.mem_write(mapping+0x6c,bytes.fromhex(x)+bytes.fromhex(y));self.call(0x14af3e,mapping)
            elif kind==1:
                self.renders+=1;self.reads=[]
                for ch in range(channels):self.memory_floats(DATA+ch*STRIDE,*([0.125]*(a+8)))
                before=self.uc.mem_read(VOICE+0x92,1)[0];leading=self.word(VOICE+0x88)
                self.call(0x1532f8,VOICE,0,OUTPUTS,a);is_released,active=self.uc.mem_read(VOICE+0x91,2)
                status=2 if not before else 0 if active else 1
                written=max(leading,0)+sum(n for ch,_,n in self.reads if ch==0) if before and has_file and not waiting else 0
                self.blocked+=int(before and (not has_file or waiting));self.read_count+=len(self.reads)
                self.padded_reads+=sum(first+n>self.frames for _,first,n in self.reads)
                output+=struct.pack('<BiBB5i',status,written,active,is_released,self.word(VOICE+0xb4),self.word(VOICE+0x88),
                    self.word(VOICE+0x9c),self.word(VOICE+0xa0),self.word(VOICE+0xa4))
                output+=self.uc.mem_read(VOICE+0xc8,24)+self.ramp_bytes()+self.uc.mem_read(VOICE+0xe0,24)
                for ch in range(channels):output+=self.uc.mem_read(DATA+ch*STRIDE,(a+8)*4)
            else:raise ValueError(kind)
        return bytes(output)

def compare(binary,runner,prefix,platform):
    oracle=MappingVoiceOracle(binary);probe=NativeProbe(prefix+[str(runner.resolve())],timeout_seconds=60);cases=[];total=renders=reads=replacements=padded=blocked=0
    for case in fixtures():
        raw=oracle.write_archive(fixture(case['loop'],case['mix']).objects);case['program_state_hex']=raw.hex()
        expected=oracle.execute(raw,case);actual=probe.run(wire(case),len(expected))
        if actual.returncode or actual.stdout!=expected:
            folder=Path('work/ela041/voice-failures');folder.mkdir(parents=True,exist_ok=True)
            for name,b in [('fixture',wire(case)),('original',expected),('native',actual.stdout),('stderr',actual.stderr)]: (folder/(name+'.bin')).write_bytes(b)
            at=next((i for i,(a,b) in enumerate(zip(expected,actual.stdout)) if a!=b),min(len(expected),len(actual.stdout)))
            raise ValueError(f'{case["name"]}: exit={actual.returncode}, mismatch={at}, expected={expected[at:at+32].hex()}, actual={actual.stdout[at:at+32].hex()}')
        case.update(compared_bytes=len(expected),render_calls=oracle.renders,provider_calls=oracle.read_count,replacements=oracle.replacements,
                    padded_provider_calls=oracle.padded_reads,blocked_render_calls=oracle.blocked,sha256=hashlib.sha256(expected).hexdigest());cases.append(case)
        total+=len(expected);renders+=oracle.renders;reads+=oracle.read_count;replacements+=oracle.replacements;padded+=oracle.padded_reads;blocked+=oracle.blocked
    probe.close()
    return dict(checkpoint='ELA041',platform=platform,original_i386_sha256=SHA,original_voice_and_chunk_renderers_executed=True,
                sequences=len(cases),render_calls=renders,provider_calls=reads,replacements=replacements,padded_provider_calls=padded,blocked_render_calls=blocked,
                compared_bytes=total,all_bytes_match=True,native_reads_use_actual_cache_clients_and_refill=True,
                original_PCM_provider_bound_to_numeric_fixture=True,original_full_cache_file_pipeline_executed_in_this_voice_probe=False,
                output_states_and_guard_samples_compared=True,audio_unit_built=False,cases=cases)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('runner',type=Path)
    p.add_argument('--runner-prefix',action='append',default=[]);p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True)
    a=p.parse_args();r=compare(a.binary,a.runner,a.runner_prefix,a.platform);a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(r,indent=2)+'\n')
    print(json.dumps({k:v for k,v in r.items() if k!='cases'}))
