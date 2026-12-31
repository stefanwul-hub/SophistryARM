#!/usr/bin/env python3
"""Run pinned i386 thread-map/TLS/center policy and render-worker loop control."""
import argparse,hashlib,json,struct
from pathlib import Path
from thread_worker_fixtures import fixtures,wire
from original_cache_oracle import OriginalCacheOracle
from native_probe import NativeProbe
from legacy_image import SHA
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EBP

MAP,LOCK,LOCK_VT,SEMAPHORE,THREADS,POOLS,CENTERS,POOL_VT=0x520000,0x530000,0x531000,0x534000,0x550000,0x580000,0x600000,0x532000
def pack(v):return struct.pack('<'+'i'*len(v),*v)
def signed(v):return v-0x100000000 if v&0x80000000 else v

class ThreadOracle(OriginalCacheOracle):
    def __init__(self,binary):
        super().__init__(binary)
        for at,handler in {0x2dc66:lambda:self.finish(),0x29d44:self.pool_init,0x2a0d6:lambda:self.finish(),
            0x2dfa6:lambda:self.finish(self.arguments(1)[0]),0x18bfe4:lambda:self.event_return(8),
            0x500a00:lambda:self.finish(),0x500a10:lambda:self.release(1),0x500a20:lambda:self.release(2),0x500a30:self.invoke}.items():
            self.uc.hook_add(UC_HOOK_CODE,lambda *unused,handler=handler:handler(),begin=at,end=at)
        self.import_handlers.update({'__Znwm':self.allocate,'_pthread_self':lambda:self.finish(self.token),
                                     '_pthread_getspecific':self.get_specific,'_pthread_setspecific':self.set_specific})
        self.put(LOCK,LOCK_VT);self.put(LOCK_VT+0x1a4,0x500a00);self.put(LOCK_VT+0x1ac,0x500a00)
        self.put(POOL_VT+0x44,0x500a20);self.put(0x3725c8+0x44,0x500a10)
    def event(self,*v):self.events.append([*v,*([0]*(4-len(v)))])
    def event_return(self,k):self.event(k);self.finish()
    def thread_id(self,p):return (p-THREADS)//0x80 if p else 0
    def pool_id(self,p):return 2000+(p-POOLS)//0x40 if p else 0
    def center_id(self,p):return (p-CENTERS)//0x40 if p else 0
    def new_thread(self):
        self.objects+=1;self.event(1,self.objects);p=THREADS+self.objects*0x80;self.uc.mem_write(p,b'\xa5'*0x40);return p
    def allocate(self):
        n,=self.arguments(1)
        if n==0x40:p=self.new_thread()
        elif n==0x20:p=POOLS+self.objects*0x40;self.uc.mem_write(p,bytes(0x20));self.event(2,2000+self.objects)
        elif n==0x1c:self.centers+=1;p=CENTERS+self.centers*0x40;self.uc.mem_write(p,bytes(0x1c));self.event(5,self.centers)
        else:raise ValueError(n)
        self.finish(p)
    def pool_init(self):p,=self.arguments(1);self.put(p,POOL_VT);self.finish()
    def get_specific(self):p=self.tls.get(self.token,0);self.event(3,signed(self.token),self.thread_id(p));self.finish(p)
    def set_specific(self):_,p=self.arguments(2);self.tls[self.token]=p;self.event(4,signed(self.token),self.thread_id(p));self.finish()
    def release(self,kind):p,=self.arguments(1);self.event(6,kind,self.center_id(p) if kind==1 else self.pool_id(p));self.finish()
    def invoke(self):
        p,=self.arguments(1);self.event(7,self.thread_id(p),self.uc.mem_read(p+0x3d,1)[0],self.thread_id(self.tls.get(self.token,0)));self.finish()
    def snapshot(self,result,previous):
        rows=[]
        for i in range(1024):
            at=MAP+i*12
            if self.uc.mem_read(at+8,1)[0]:rows.append([i,self.word(at),self.thread_id(self.word(at+4))])
        values=[result,len(rows),self.objects,int(self.enabled),len(self.events)-previous]
        for r in rows:values+=r
        for i in range(1,self.objects+1):
            p=THREADS+i*0x80;main,running=struct.unpack('<bb',self.uc.mem_read(p+0x3c,2))
            values += [self.word(p+0xc),self.center_id(self.word(p+0x24)),self.pool_id(self.word(p+0x1c)),main,running]
        return pack(values)+b''.join(pack(r) for r in self.events[previous:])
    def execute(self,case):
        self.events=[];self.objects=self.centers=0;self.tls={};self.token=0;self.enabled=bool(case['header'][1])
        self.put(0x3d41a8,1,int(self.enabled),SEMAPHORE,LOCK,MAP);self.uc.mem_write(MAP,bytes(0x3000));out=b'';previous=0
        def thread(i):return THREADS+i*0x80 if i else 0
        def bind(token):
            p=self.call(0x4084c,token);return self.thread_id(self.word(p+4)) if p else 0
        for k,a,b,c in case['ops']:
            result=0
            if k==1:self.token=a&0xffffffff;result=self.thread_id(self.call(0x410a8))
            elif k==2:result=bind(a)
            elif k==3:self.call(0x40636,thread(a))
            elif k==4:result=self.call(0x40b74)
            elif k==5:result=self.thread_id(self.call(0x40b9c,a))
            elif k==6:result=self.center_id(self.call(0x40bfe,thread(a)))
            elif k==7:self.call(0x41314,thread(a))
            elif k==8:
                self.token=b&0xffffffff;self.put(thread(a)+0xc,b,0x500a30,thread(a));self.call(0x40fd2,thread(a))
            elif k==9:self.enabled=bool(a);self.put(0x3d41ac,int(self.enabled))
            elif k==10:self.tls[a&0xffffffff]=thread(b)
            elif k==11:p=self.new_thread();self.call(0x4076a,p);self.put(p+0xc,a);result=self.objects
            elif k==12:self.uc.mem_write(thread(a)+0x3c,bytes([b&255]))
            elif k==14:
                for i in range(a):result=bind(b+i)
            elif k==15:
                for i in range(1,self.objects+1):self.call(0x41314,thread(i))
            else:raise ValueError(k)
            out+=self.snapshot(result,previous);previous=len(self.events)
        return out

CTRL,POOL,CENTER,THREAD,POOL_TABLE,CENTER_TABLE=0x540000,0x541000,0x542000,0x543000,0x544000,0x545000
class WorkerOracle(OriginalCacheOracle):
    def __init__(self,binary):
        super().__init__(binary)
        hooks={0x1e688:lambda:self.finish(),0x2dfa6:lambda:self.finish(self.arguments(1)[0]),0x7a8da:self.process,
               0x6d8fe:lambda:self.finish(CENTER),0x1ea42:lambda:self.event_return(4),
               0x410a8:self.current,0x7a40e:self.remove,0x500a00:lambda:self.event_return(3),0x500a10:lambda:self.event_return(8)}
        for at,h in hooks.items():self.uc.hook_add(UC_HOOK_CODE,lambda *unused,h=h:h(),begin=at,end=at)
        self.import_handlers.update({'__Znwm':self.allocate,'_thread_switch':self.sleep,'_mach_host_self':lambda:self.finish(1),'_host_info':self.cpu})
        self.put(POOL,POOL_TABLE);self.put(POOL_TABLE+0x44,0x500a10);self.put(CENTER,CENTER_TABLE);self.put(CENTER_TABLE+0x1c0,0x500a00)
    def event(self,k,b=0,c=0,d=0):
        self.events.append([k,b,c,d])
        if k==self.phase and (k==1 or self.iteration==self.limit):self.uc.mem_write(CTRL+0x3c,b'\1')
    def event_return(self,k):self.event(k);self.finish()
    def allocate(self):assert self.arguments(1)==(0x14,);self.event(1);self.finish(POOL)
    def process(self):assert self.arguments(1)==(CTRL,);self.iteration+=1;self.event(2);self.finish()
    def current(self):self.event(6);self.finish(THREAD)
    def remove(self):assert self.arguments(2)==(CTRL,THREAD);self.event(7,1);self.finish()
    def sleep(self):
        assert self.arguments(3)==(0,2,100)
        low,high=struct.unpack('<ii',self.uc.mem_read(self.uc.reg_read(UC_X86_REG_EBP)+8,8));self.event(5,low,high,100);self.finish()
    def cpu(self):_,kind,p,count=self.arguments(4);assert kind==1;self.put(p+4,self.cpus);self.finish(0 if self.cpu_ok else 1)
    def execute(self,case):
        _,stop,self.phase,self.limit,self.cpu_ok,self.cpus=case['header'];self.events=[];self.iteration=0
        self.uc.mem_write(CTRL,bytes(0x50));self.uc.mem_write(CTRL+0x3c,bytes([stop]));count=self.call(0x40f88)
        self.call(0x7a988,CTRL)
        return pack([count,len(self.events)])+b''.join(pack(r) for r in self.events)

def compare(binary,runner,prefix,platform):
    registry=ThreadOracle(binary);worker=WorkerOracle(binary);probe=NativeProbe(prefix+[str(runner.resolve())],timeout_seconds=60);cases=[];total=transitions=events=0
    for case in fixtures():
        oracle=registry if case['header'][0]==1 else worker;expected=oracle.execute(case);actual=probe.run(wire(case),len(expected))
        if actual.returncode or actual.stdout!=expected:
            folder=Path('work/ela042/policy-failures');folder.mkdir(parents=True,exist_ok=True)
            for name,b in [('fixture',wire(case)),('original',expected),('native',actual.stdout),('stderr',actual.stderr)]: (folder/(name+'.bin')).write_bytes(b)
            at=next((i for i,(a,b) in enumerate(zip(expected,actual.stdout)) if a!=b),min(len(expected),len(actual.stdout)))
            raise ValueError(f'{case["name"]}: exit={actual.returncode}, mismatch={at}, expected={expected[at:at+32].hex()}, actual={actual.stdout[at:at+32].hex()}')
        case.update(compared_bytes=len(expected),events=len(oracle.events),sha256=hashlib.sha256(expected).hexdigest());cases.append(case)
        total+=len(expected);transitions+=len(case.get('ops',[]));events+=len(oracle.events)
    checked=probe.run(pack([0]),8);assert checked.returncode==0 and checked.stdout==pack([6,1]);probe.close()
    return dict(checkpoint='ELA042',platform=platform,original_i386_sha256=SHA,original_thread_map_and_render_worker_loop_executed=True,
                sequences=len(cases),registry_sequences=sum(c['header'][0]==1 for c in cases),worker_loop_sequences=sum(c['header'][0]==2 for c in cases),
                registry_transitions=transitions,events=events,compared_bytes=total,native_guards=6,all_bytes_match=True,
                boundaries=['GN base/list/reference/allocation and map initialization locks','pthread identity/TLS and startup semaphore','thread callback and diagnostic-free successful OS sleep','pending render/notification/pool services in worker loop','host_info result'],
                actual_OS_threads_or_GN_autorelease_pools_executed_in_this_policy_probe=False,audio_unit_built=False,cases=cases)
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('runner',type=Path);p.add_argument('--runner-prefix',action='append',default=[])
    p.add_argument('--platform',required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args();r=compare(a.binary,a.runner,a.runner_prefix,a.platform)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(r,indent=2)+'\n');print(json.dumps({k:v for k,v in r.items() if k not in ('cases','boundaries')}))
