#!/usr/bin/env python3
"""Compare original mapping replacement, two-client preparation and waiting getter."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from mapping_file_client_fixtures import fixtures,wire
from original_cache_oracle import OriginalCacheOracle
from native_probe import NativeProbe
from legacy_image import SHA
from unicorn import UC_HOOK_CODE

MAPPING,FILES,CLIENTS,FILE_VTABLE,CLIENT_VTABLE,CONTEXT=0x540000,0x541000,0x550000,0x542000,0x543000,0x544000
def pack(v):return struct.pack('<'+'i'*len(v),*v)

class MappingClientOracle(OriginalCacheOracle):
    def __init__(self,binary):
        super().__init__(binary)
        hooks={0x79a9c:self.cache_context,0x79e7e:self.is_cached,0x79ec4:lambda:self.usage(1),0x79faa:lambda:self.usage(2),
               0x1ac7dc:self.close,0x1aca46:self.acquire,0x1ae634:self.release,
               0x1f0c06:lambda:self.request(9),0x1f0b98:lambda:self.request(10),
               0x500a00:lambda:self.reference(1,1),0x500a10:lambda:self.reference(2,1),
               0x500a20:lambda:self.reference(1,2),0x500a30:lambda:self.reference(2,2)}
        for at,handler in hooks.items():self.uc.hook_add(UC_HOOK_CODE,lambda *unused,handler=handler:handler(),begin=at,end=at)
        self.put(FILE_VTABLE+0x40,0x500a00,0x500a10);self.put(CLIENT_VTABLE+0x40,0x500a20,0x500a30)
    @staticmethod
    def file_id(file):return (file-FILES)//0x100 if file else 0
    @staticmethod
    def client_id(client):return (client-CLIENTS)//0x20 if client else 0
    def event(self,*v):self.events.append([*v,*([0]*(4-len(v)))] )
    def cache_context(self):self.event(1,int(self.available));self.finish(CONTEXT if self.available else 0)
    def is_cached(self):
        _,file=self.arguments(2);f=self.file_id(file);result=bool(self.cached&(1<<(f-1)));self.event(2,f,int(result))
        if self.flip_file==f:
            if self.flip_value:self.cached|=1<<(f-1)
            else:self.cached&=~(1<<(f-1))
            self.flip_file=0
        self.finish(int(result))
    def usage(self,op):_,file=self.arguments(2);self.event(4 if op==1 else 5,self.file_id(file));self.finish()
    def close(self):file,=self.arguments(1);self.event(3,self.file_id(file));self.finish()
    def acquire(self):
        file,=self.arguments(1);self.count+=1;client=CLIENTS+self.count*0x20
        self.put(client,CLIENT_VTABLE);self.put(client+0xc,file);self.event(6,self.file_id(file),self.count);self.finish(client)
    def release(self):
        file,client=self.arguments(2);self.event(8,self.file_id(file),self.client_id(client));self.put(client+0xc,0);self.finish()
    def reference(self,op,kind):
        obj,=self.arguments(1);self.event(7,op,kind,self.file_id(obj) if kind==1 else self.client_id(obj));self.finish(obj)
    def request(self,kind):
        client,first,count,*times=self.arguments(7)
        assert times==[0,0x40590000,0,0x40590000]
        self.event(kind,self.client_id(client),struct.unpack('<i',struct.pack('<I',first))[0],struct.unpack('<i',struct.pack('<I',count))[0]);self.finish()
    def diagnostic(self,*unused):
        text,first,last=self.arguments(3)
        assert bytes(self.uc.mem_read(text,100)).split(b'\0')[0]==b'ETKeyMapping::adjustSoundFileClients failed startSampleIndex:%d stopSampleIndex:%d'
        self.event(11,first,last);self.finish()
    def execute(self,case):
        self.events=[];self.available=True;self.cached=self.flip_file=self.flip_value=self.count=0
        self.uc.mem_write(MAPPING,bytes(0xb0));self.put(MAPPING+0x94,-1,-1);self.uc.mem_write(CLIENTS,bytes(0x10000))
        for f,(frames,rate) in enumerate(case['files'],1):
            file=FILES+f*0x100;self.uc.mem_write(file,bytes(0x80));self.put(file,FILE_VTABLE);self.put(file+0x24,frames)
            self.uc.mem_write(file+0x18,struct.pack('<d',rate))
        out=b'';previous=0
        for kind,a,b,c,x,y in case['ops']:
            if kind==1:
                self.uc.mem_write(MAPPING+0x6c,bytes.fromhex(x)+bytes.fromhex(y));self.call(0x14b252,MAPPING,FILES+a*0x100 if a else 0)
            elif kind==2:self.call(0x14ad4e,MAPPING,a,b)
            elif kind==3:self.available=bool(a)
            elif kind==4:self.cached=a
            elif kind==5:self.flip_file=a;self.flip_value=b
            elif kind==6:self.put(FILES+a*0x100+0x24,b);self.uc.mem_write(FILES+a*0x100+0x18,struct.pack('<d',struct.unpack('<f',bytes.fromhex(x))[0]))
            elif kind==7:self.uc.mem_write(MAPPING+0xa0,bytes([a]))
            else:raise ValueError(kind)
            first=self.word(MAPPING+0x8c);second=self.word(MAPPING+0x90);selected=self.call(0x14a466,MAPPING)
            out+=pack([self.client_id(first),self.client_id(second),self.file_id(self.word(first+0xc)) if first else 0,
                       self.word(MAPPING+0x94),self.word(MAPPING+0x98),self.uc.mem_read(MAPPING+0xa0,1)[0],self.client_id(selected),self.count,len(self.events)-previous])
            out+=b''.join(pack(event) for event in self.events[previous:]);previous=len(self.events)
        return out

def compare(binary,runner,prefix,platform):
    oracle=MappingClientOracle(binary);probe=NativeProbe(prefix+[str(runner.resolve())]);cases=[];total=transitions=events=0
    for case in fixtures():
        expected=oracle.execute(case);data=wire(case);actual=probe.run(data,len(expected))
        if actual.returncode or actual.stdout!=expected:
            folder=Path('work/ela041/failures');folder.mkdir(parents=True,exist_ok=True)
            for name,b in [('fixture',data),('original',expected),('native',actual.stdout),('stderr',actual.stderr)]: (folder/(name+'.bin')).write_bytes(b)
            at=next((i for i,(a,b) in enumerate(zip(expected,actual.stdout)) if a!=b),min(len(expected),len(actual.stdout)))
            raise ValueError(f'{case["name"]}: exit={actual.returncode}, mismatch={at}, expected={expected[at:at+32].hex()}, actual={actual.stdout[at:at+32].hex()}')
        case.update(compared_bytes=len(expected),events=len(oracle.events),sha256=hashlib.sha256(expected).hexdigest());cases.append(case)
        total+=len(expected);transitions+=len(case['ops']);events+=len(oracle.events)
    checked=probe.run(pack([0]),8);assert checked.returncode==0 and checked.stdout==pack([2,1]);probe.close()
    return dict(checkpoint='ELA041',platform=platform,original_i386_sha256=SHA,original_mapping_client_replacement_adjustment_and_waiting_getter_executed=True,
                sequences=len(cases),transitions=transitions,events=events,compared_bytes=total,native_guards=2,all_bytes_match=True,
                original_functions=['0x14b252','0x14ad4e','0x14a466','0x1f0b58','0x1ab7c0','0x1ab7a0'],
                boundaries=['cache context/membership/usage','GN object references and client factory/release','file close','client prepare/range calls','diagnostic sink'],
                cache_refill_and_file_client_bodies_executed_in_this_policy_probe=False,audio_unit_built=False,cases=cases)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('runner',type=Path)
    p.add_argument('--runner-prefix',action='append',default=[]);p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True)
    a=p.parse_args();r=compare(a.binary,a.runner,a.runner_prefix,a.platform);a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(r,indent=2)+'\n')
    print(json.dumps({k:v for k,v in r.items() if k not in ('cases','boundaries')}))
