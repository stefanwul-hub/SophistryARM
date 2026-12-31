#!/usr/bin/env python3
"""Execute original file-client creation, ranges, release and cache records.

GN base/ref/list storage, successful client allocation, cache construction and
the refill invocation are bound. The real getClient/releaseClient, getters,
setters, range helpers, record acquisition/release/request and timer stop run.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from file_client_fixtures import fixtures, wire
from legacy_image import SHA
from native_probe import NativeProbe
from original_cache_oracle import OriginalCacheOracle, CACHE, CLIENTS
from unicorn import UC_HOOK_CODE

FILE,READER,VTABLE,FILE_VTABLE,CACHE_VTABLE,TIMER,LIST,OBJECTS=0x540000,0x541000,0x542000,0x542400,0x542800,0x544000,0x545000,0x550000


def pack(values):return struct.pack('<'+'i'*len(values),*values)


class FileClientOracle(OriginalCacheOracle):
    def __init__(self,binary):
        super().__init__(binary)
        hooks={0x2dc66:lambda:self.finish(),0x2dfa6:lambda:self.finish(self.arguments(1)[0]),
               0x1ac9dc:self.ensure,0x2bb40:self.append,0x2aaae:self.remove,0x29ddc:lambda:self.finish(len(self.live)),
               0x6f75c:lambda:self.event_return(4),0x500a00:lambda:self.event_return(2,1),
               0x500a10:lambda:self.event_return(2,2),0x500a20:self.frame_count,0x500a30:lambda:self.event_return(3),
               0x500a40:lambda:self.event_return(5),0x500a50:lambda:self.finish()}
        for at,handler in hooks.items():
            self.uc.hook_add(UC_HOOK_CODE,lambda *unused,handler=handler:handler(),begin=at,end=at)
        self.import_handlers['__Znwm']=self.allocate_client
        self.put(VTABLE+0x40,0x500a50,0x500a50);self.put(VTABLE+0x1bc,0x500a20)
        self.put(FILE_VTABLE+0x40,0x500a00,0x500a10)
        self.put(CACHE_VTABLE+0x44,0x500a40);self.put(CACHE_VTABLE+0x1a8,0x500a30)
        self.put(0x39b8e8+0x40,0x500a50,0x500a50)
        self.put(READER,VTABLE);self.put(TIMER,VTABLE)

    def event_return(self,kind,value=0):self.events.append([kind,value,0,0]);self.finish()
    def allocate_client(self):
        assert self.arguments(1)==(32,)
        pointer=OBJECTS+self.selected*0x100;self.uc.mem_write(pointer,b'\xa5'*32);self.finish(pointer)
    def ensure(self):
        h=self.case['header'];self.generation+=1;self.events.append([1,self.generation,0,0])
        self.uc.mem_write(CACHE,bytes(0x60));self.uc.mem_write(CLIENTS,bytes(512*12))
        self.put(CACHE,CACHE_VTABLE);self.put(CACHE+0x24,512);self.put(CACHE+0x2c,TIMER)
        self.put(CACHE+0x40,CLIENTS,0);self.put(CACHE+0x4c,h[4],h[3]);self.put(FILE+0xc,CACHE);self.finish()
    def append(self):
        _,client=self.arguments(2);self.live.append((client-OBJECTS)//0x100);self.finish()
    def remove(self):
        _,client=self.arguments(2);self.live.remove((client-OBJECTS)//0x100);self.finish()
    def frame_count(self):
        self.events.append([6,self.query,0,0]);self.finish(self.query)
    def snapshot(self):
        active=bool(self.word(FILE+0xc));high=self.word(CACHE+0x44) if active else 0
        values=[1,int(active),high,len(self.live),*self.live]
        for i in range(16):
            at=OBJECTS+i*0x100;read,ahead=self.word(at+0x10),self.word(at+0x14)
            values += [int(bool(self.word(at+0xc))), (read-CLIENTS)//12 if read else -1,
                       (ahead-CLIENTS)//12 if ahead else -1,self.word(at+0x18),self.word(at+0x1c)]
        for i in range(high):
            at=CLIENTS+i*12;values += [self.uc.mem_read(at,1)[0],self.word(at+4),self.word(at+8)]
        return pack(values)
    def execute(self,case):
        self.case=case;h=case['header'];self.query=h[1];self.live=[];self.events=[];self.generation=0
        self.uc.mem_write(FILE,bytes(0x80));self.put(FILE,FILE_VTABLE);self.put(FILE+0x24,h[0],LIST)
        self.put(FILE+0x54,READER if h[2] else 0);self.uc.mem_write(FILE+0x18,struct.pack('<d',44100))
        self.uc.mem_write(OBJECTS,bytes(16*0x100));answer=b''
        for kind,index,first,count,before,after in case['ops']:
            self.selected=index;client=OBJECTS+index*0x100;times=bytes.fromhex(before)+bytes.fromhex(after)
            if kind==1:assert self.call(0x1aca46,FILE)==client
            elif kind==2:self.call(0x1ae634,FILE,client)
            elif kind==3:self.call_packed(0x1f0b98,pack([client,first,count])+times)
            elif kind==4:self.call_packed(0x1f0c06,pack([client,first,count])+times)
            elif kind==5:self.call(0x1f0d32,client)
            elif kind==6:self.call_packed(0x1aee34,pack([FILE,client])+times)
            elif kind==7:self.put(FILE+0x24,first);self.put(FILE+0x54,READER if index else 0);self.query=count
            else:raise ValueError(kind)
            answer+=self.snapshot()
        return answer+pack([len(self.events)])+b''.join(pack(event) for event in self.events)


def compare(binary,runner,prefix,platform):
    oracle=FileClientOracle(binary);native=NativeProbe(prefix+[str(runner.resolve())],timeout_seconds=60)
    cases=[];total=transitions=events=0
    for case in fixtures():
        expected=oracle.execute(case);data=wire(case);actual=native.run(data,len(expected))
        if actual.returncode or actual.stdout!=expected:
            folder=Path('work/ela040/failures');folder.mkdir(parents=True,exist_ok=True)
            for name,b in [('fixture',data),('original',expected),('native',actual.stdout),('stderr',actual.stderr)]:
                (folder/(name+'.bin')).write_bytes(b)
            at=next((i for i,(a,b) in enumerate(zip(expected,actual.stdout)) if a!=b),min(len(expected),len(actual.stdout)))
            raise ValueError(f'{case["name"]}: exit={actual.returncode}, mismatch={at}, expected={expected[at:at+32].hex()}, actual={actual.stdout[at:at+32].hex()}')
        case.update(compared_bytes=len(expected),events=len(oracle.events),sha256=hashlib.sha256(expected).hexdigest());cases.append(case)
        total+=len(expected);transitions+=len(case['ops']);events+=len(oracle.events)
    checks=native.run(pack([0,0,0,0,0,-1]),8);assert checks.returncode==0 and checks.stdout==pack([11,1]);native.close()
    return dict(checkpoint='ELA040',platform=platform,original_i386_sha256=SHA,original_file_client_policy_executed=True,
                sequences=len(cases),transitions=transitions,events=events,compared_bytes=total,native_guards=11,
                all_bytes_match=True,boundaries=['GN base/reference/list storage','successful client allocation','cache construction','refill call','timer cancel'],
                original_cache_record_and_timer_stop_code_executed=True,actual_refill_executed_in_this_policy_probe=False,
                os_timer_scheduling_tested=False,audio_unit_built=False,cases=cases)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('runner',type=Path)
    p.add_argument('--runner-prefix',action='append',default=[]);p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True)
    a=p.parse_args();r=compare(a.binary,a.runner,a.runner_prefix,a.platform);a.output.parent.mkdir(parents=True,exist_ok=True)
    a.output.write_text(json.dumps(r,indent=2)+'\n');print(json.dumps({k:v for k,v in r.items() if k not in ('cases','boundaries')}))
