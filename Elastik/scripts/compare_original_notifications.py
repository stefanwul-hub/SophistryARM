#!/usr/bin/env python3
"""Compare actual i386 local/distributed notification policies with native C++."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from original_cache_oracle import OriginalCacheOracle
from native_probe import NativeProbe
from notification_fixtures import fixtures,wire,text
from legacy_image import SHA
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP,UC_X86_REG_EBP

CENTERS,QUEUES,ARRAYS,LOCKS,THREADS=0x520000,0x521000,0x522000,0x523000,0x530000
VT,RECORD_DATA,STRINGS,OBJECTS=0x540000,0x542000,0x550000,0x560000
NOOP,EQUAL,DELIVER,MUTATE=0x500c00,0x500c10,0x500c20,0x500c30
CLOCK,CLOCK_VALUE,SHIMS=0x500f00,0x500f20,0x5c0000
DISTRIBUTED=0x524000
MESSAGES={
 b'GNNotificationCenter: Cannot post notification with notificationName == 0':1,
 b'GNNotificationCenter: Cannot post notification with sender == 0':2,
 b'postNotification(..., GNPostASAP) is obsolete. Use GNNotificationCenter::getDistributedCenter()':3,
 b'The sender of a notification is damaged, so we skip sending the notification.':4,
 b'GNDistributedNotificationCenter::postNotification(..., GNPostNow) is not supported. Use GNPostWhenIdle.':5}
def pack(*v):return struct.pack('<'+'i'*len(v),*v)

class NotificationOracle(OriginalCacheOracle):
    def __init__(self,binary,case):
        super().__init__(binary);self.case=case;self.heap=0x600000;self.events=[];self.lists={};self.records={}
        self.alive=[False]+[True]*8;self.main=case['main'];self.attached=list(case['attached']);self.actions={int(k):list(v) for k,v in case['actions'].items()};self.shims=0
        self.names={STRINGS+i*0x100:s for i,s in enumerate(case['names'])}
        self.objects={OBJECTS+i*0x100:i for i in range(1,9)}
        handlers={NOOP:self.identity,EQUAL:self.equal,DELIVER:self.deliver,MUTATE:self.mutate,
                  0x2dc66:self.identity,0x2dfa6:self.identity,0x2e058:self.valid,
                  0x41be2:self.count,0x41c54:self.at_record,0x42ffe:self.append_record,0x41fc6:self.remove_record,
                  0x29d44:self.construct_list,0x29ddc:self.count,0x2a364:self.at_list,0x2bb40:self.append_list,0x2a62c:self.remove_list,
                  0xaecc:self.allocate,0x6f04a:self.mutex_ctor,0x40ac2:self.identity,0x40af4:self.identity,
                  0x40b74:self.thread_count,0x40b9c:self.thread_at,0x410a8:self.current_thread,0x40c6a:self.is_main}
        for at,handler in handlers.items():self.uc.hook_add(UC_HOOK_CODE,handler,begin=at,end=at)
        self.import_handlers.update(__Znwm=self.allocate,_free=self.noop,_vsprintf=self.vsprintf,_puts=self.puts,
            _GetCurrentEventTime=self.clock,_CreateEvent=self.create_event,_GetMainEventQueue=self.main_queue,_PostEventToQueue=self.post_event)
        self.put(VT+0x40,NOOP,NOOP,NOOP);self.put(VT+0x88,EQUAL,DELIVER);self.put(VT+0x1a4,NOOP);self.put(VT+0x1ac,NOOP)
        for at in self.names:self.put(at,VT)
        for at in self.objects:self.put(at,VT)
        for i in range(3):
            c,q,a,l= CENTERS+i*0x100,QUEUES+i*0x100,ARRAYS+i*0x100,LOCKS+i*0x100
            self.put(c,0x3725c8);self.put(c+0xc,q,l,a,l);self.put(q,VT);self.put(a,VT);self.put(l,VT)
            self.lists[q]=[];self.records[a]=[];self.put(THREADS+i*0x100+0x24,c if self.attached[i] else 0)
        self.put(DISTRIBUTED,0x3727a8)
        for at in [0x37e808,0x36e8e8]:self.put(at+0x40,NOOP,NOOP,NOOP)
        self.uc.mem_write(CLOCK,b'\xdd\x05'+struct.pack('<I',CLOCK_VALUE)+b'\xc3');self.uc.mem_write(CLOCK_VALUE,struct.pack('<d',0.0))
        self.put(0x3d3f0c,0);self.uc.mem_write(0x3d3ef8,b'\0')
    def reserve(self,count):
        p=self.heap;self.heap+=(max(1,count)+15)&~15;assert self.heap<0x6e0000;self.uc.mem_write(p,bytes(self.heap-p));return p
    def allocate(self,*unused):n,=self.arguments(1);self.finish(self.reserve(n))
    def identity(self,*unused):p,=self.arguments(1);self.finish(p)
    def noop(self):self.finish()
    def cbytes(self,p):return bytes(self.uc.mem_read(p,4096)).split(b'\0',1)[0]
    def name(self,index):return 0 if index<0 else STRINGS+index*0x100
    def object(self,id):return 0 if not id else OBJECTS+id*0x100
    def token(self,p):return 0 if not p else self.objects[p]
    def owner(self):
        p=self.word(self.uc.reg_read(UC_X86_REG_EBP)+8)
        return (p-CENTERS)//0x100 if CENTERS<=p<CENTERS+3*0x100 else -1
    def equal(self,*unused):a,b=self.arguments(2);self.finish(int(bool(b) and self.names[a]==self.names[b]))
    def valid(self,*unused):p,=self.arguments(1);self.finish(int(self.alive[self.objects[p]]) if p in self.objects else int(bool(p)))
    def count(self,*unused):obj,=self.arguments(1);self.finish(len(self.records[obj] if obj in self.records else self.lists[obj]))
    def sync_records(self,obj):
        index=(obj-ARRAYS)//0x100;base=RECORD_DATA+index*0x1000
        for i,row in enumerate(self.records[obj]):self.put(base+i*12,*row)
    def at_record(self,*unused):
        obj,index=self.arguments(2);assert index<len(self.records[obj]);self.finish(RECORD_DATA+(obj-ARRAYS)//0x100*0x1000+index*12)
    def append_record(self,*unused):
        obj,p=self.arguments(2);self.records[obj].append(struct.unpack('<3I',self.uc.mem_read(p,12)));self.sync_records(obj);self.finish()
    def remove_record(self,*unused):obj,index=self.arguments(2);del self.records[obj][index];self.sync_records(obj);self.finish()
    def construct_list(self,*unused):obj,=self.arguments(1);self.put(obj,VT);self.lists[obj]=[];self.finish(obj)
    def at_list(self,*unused):obj,index=self.arguments(2);self.finish(self.lists[obj][index])
    def append_list(self,*unused):obj,p=self.arguments(2);self.lists[obj].append(p);self.finish()
    def remove_list(self,*unused):obj,index=self.arguments(2);del self.lists[obj][index];self.finish()
    def mutex_ctor(self,*unused):obj,=self.arguments(1);self.put(obj,VT);self.finish(obj)
    def vsprintf(self):
        dest,fmt,args=self.arguments(3);s=self.cbytes(fmt);assert b'%' not in s;self.uc.mem_write(dest,s+b'\0');self.finish(len(s))
    def puts(self):p,=self.arguments(1);self.warning(self.cbytes(p));self.finish()
    def diagnostic(self,*unused):p,=self.arguments(1);self.warning(self.cbytes(p));self.finish()
    def warning(self,s):
        if s not in MESSAGES:raise ValueError('Unexpected notification diagnostic '+repr(s))
        self.events.append((2,-1,0,0,0,MESSAGES[s],''))
    def clock(self):self.uc.reg_write(UC_X86_REG_EIP,CLOCK)
    def create_event(self):
        args=self.arguments(7);assert args[:3]==(0,0x61707077,0x646e6f74) and args[5]==1;self.put(args[6],0x570000);self.finish()
    def main_queue(self):self.finish(0x570020)
    def post_event(self):
        assert self.arguments(3)==(0x570020,0x570000,2);self.events.append((3,-1,0,0,0,0,''));self.finish()
    def thread_count(self,*unused):self.finish(3)
    def thread_at(self,*unused):i,=self.arguments(1);assert i<3;self.finish(THREADS+i*0x100)
    def current_thread(self,*unused):self.finish(THREADS+0x800)
    def is_main(self,*unused):self.finish(int(self.main))
    def mutate_command(self,c):
        op,center,who,name,sender,info,mode,mask,value=c
        if op==5:self.alive[who]=bool(value)
        elif op==6:self.main=bool(value)
        elif op==7:
            self.attached[center]=bool(value);self.put(THREADS+center*0x100+0x24,CENTERS+center*0x100 if value else 0)
        else:raise ValueError(op)
    def mutate(self,*unused):self.mutate_command(list(self.arguments(9)));self.finish()
    def call_spec(self,c):
        op,at,who,name,sender,info,mode,mask,value=c;center=CENTERS+at*0x100
        if op in [0,1]:return (0x6e30e if op==0 else 0x6e4ce),[center,self.object(who),self.name(name),self.object(sender)]
        if op in [2,4]:return (0x6e00a if op==2 else 0x6ea52),[center if op==2 else DISTRIBUTED,self.name(name),self.object(sender),self.object(info),mode,mask]
        if op==3:return 0x6dea4,[center]
        if op in [5,6,7]:return MUTATE,c
        if op==8:return 0x6e740,[center,self.name(name)]
        raise ValueError(op)
    def deliver(self,*unused):
        who,n=self.arguments(2);id=self.token(who)
        self.events.append((1,self.owner(),id,self.token(self.word(n+0x10)),self.token(self.word(n+0x14)),0,self.names[self.word(n+0xc)]))
        commands=self.actions.pop(id,[])
        if not commands:self.finish();return
        at=SHIMS+self.shims*0x1000;self.shims+=1;assert self.shims<=8
        code=b'\x55\x89\xe5\x83\xe4\xf0\x83\xec\x30'
        for command in commands:
            address,args=self.call_spec(command)
            for i,arg in enumerate(args):
                code+=(b'\xc7\x04\x24' if not i else b'\xc7\x44\x24'+bytes([i*4]))+struct.pack('<I',arg&0xffffffff)
            code+=b'\xe8'+struct.pack('<i',address-(at+len(code)+5))
        code+=b'\x31\xc0\xc9\xc3';assert len(code)<0x1000
        self.uc.mem_write(at,code);self.uc.reg_write(UC_X86_REG_EIP,at)
    def snapshot(self):
        out=pack(*(int(v) for v in self.alive[1:]),int(self.main),*(int(v) for v in self.attached),*(int(bool(self.actions.get(i))) for i in range(1,9)))
        for i in range(3):
            regs=self.records[ARRAYS+i*0x100];queue=self.lists[QUEUES+i*0x100];out+=pack(len(regs))
            for who,name,sender in regs:out+=pack(self.token(who))+text(self.names[name])+pack(self.token(sender))
            out+=pack(len(queue))
            for n in queue:out+=text(self.names[self.word(n+0xc)])+pack(self.token(self.word(n+0x10)),self.token(self.word(n+0x14)))
            out+=pack(self.call(0x6e800,CENTERS+i*0x100))
        out+=pack(len(self.events))
        for t,center,who,sender,info,code,name in self.events:out+=pack(t,center,who,sender,info,code)+text(name)
        return out
    def run(self):
        out=pack(-1)+self.snapshot()
        for c in self.case['commands']:
            address,args=self.call_spec(c);value=self.call(address,*args)
            if c[0]==8:
                values=self.lists[value];out+=pack(len(values),*(self.token(v) for v in values))
            else:out+=pack(-1)
            out+=self.snapshot()
        return out

def compare(binary,probes,limit=None):
    runners=[(name,NativeProbe(command,timeout_seconds=60)) for name,command,_ in probes];cases=[]
    for index,c in enumerate(fixtures()):
        if limit and index>=limit:break
        original=NotificationOracle(binary,c);expected=original.run()
        for platform,native in runners:
            r=native.run(wire(c),len(expected))
            if r.returncode or r.stdout!=expected:
                at=next((i for i,(a,b) in enumerate(zip(expected,r.stdout)) if a!=b),min(len(expected),len(r.stdout)))
                raise ValueError(f'{index} {c["name"]} {platform}: exit {r.returncode}, mismatch {at}; expected {expected[max(0,at-16):at+48].hex()}, actual {r.stdout[max(0,at-16):at+48].hex()}; {r.stderr!r}')
        cases.append(dict(c,compared_bytes=len(expected),events=len(original.events),deliveries=sum(e[0]==1 for e in original.events),sha256=hashlib.sha256(expected).hexdigest()))
        print(f'notification {index}: matches ({c["name"]})',flush=True)
    for _,native in runners:
        r=native.run(pack(0),8);assert r.returncode==0 and struct.unpack('<2i',r.stdout)==(10,1),(r.returncode,r.stdout,r.stderr);native.close()
    return dict(checkpoint='ELA039',original_i386_sha256=SHA,sequences=len(cases),transitions=sum(len(c['commands'])+1 for c in cases),
                events=sum(c['events'] for c in cases),deliveries=sum(c['deliveries'] for c in cases),compared_bytes=sum(c['compared_bytes'] for c in cases),
                original_local_and_distributed_notification_policy_executed=True,native_validation_checks=10,
                original_functions=['0x6e00a','0x6db0a','0x6dea4','0x6e30e','0x6e4ce','0x6e740','0x6e800','0x6ea52','0xfb55a','0xfb990','0xfba1a','0xfbaa4','0xfbba4','0xfbc16'],
                boundaries=['GN base objects/allocation/references and strings','GN list/dynamic-array storage primitives','object-validity predicate and observer callback',
                            'GN mutex and thread registry','Carbon clock/event creation/main-queue posting and diagnostic delivery'],
                Carbon_event_loop_and_GN_thread_registry_ported=False,macos_executed=False,audio_unit_built=False,cases=cases)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('original',type=Path);p.add_argument('probe',type=Path);p.add_argument('--output',type=Path,required=True)
    p.add_argument('--arm64-probe',type=Path);p.add_argument('--qemu',type=Path);p.add_argument('--arm64-output',type=Path)
    p.add_argument('--sanitized-probe',type=Path);p.add_argument('--sanitized-output',type=Path);p.add_argument('--limit',type=int)
    a=p.parse_args();probes=[('linux-x86_64',[str(a.probe.resolve())],a.output)]
    if a.arm64_probe:
        if not a.qemu or not a.arm64_output:p.error('--qemu and --arm64-output required')
        probes.append(('aarch64-linux-qemu',[str(a.qemu.resolve()),str(a.arm64_probe.resolve())],a.arm64_output))
    if a.sanitized_probe:
        if not a.sanitized_output:p.error('--sanitized-output required')
        probes.append(('linux-x86_64-asan-ubsan',[str(a.sanitized_probe.resolve())],a.sanitized_output))
    report=compare(a.original,probes,a.limit)
    for name,_,path in probes:path.parent.mkdir(parents=True,exist_ok=True);path.write_text(json.dumps(dict(report,platform=name),indent=2)+'\n')
    print(json.dumps({k:report[k] for k in ['sequences','transitions','events','deliveries','compared_bytes']}))
