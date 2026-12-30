#!/usr/bin/env python3
"""Compare recursive rescan/retarget/manual clearing against the actual i386 cache."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from compare_original_render_cache import CacheOracle,CONTEXT,ROOT,METADATA,USERS,PATH_TABLE,FILES,signed
from render_cache_fixtures import string,scalar
from render_cache_directory_fixtures import fixtures,wire
from native_probe import NativeProbe
from legacy_image import SHA
from unicorn import UC_HOOK_CODE

CHILDREN,SOUND,REMOVE_DIRECTORY,DEFAULT = 0x503fa0,0x503fb0,0x503fc0,0x503fd0

class DirectoryOracle(CacheOracle):
    def __init__(self,binary,case):
        super().__init__(binary,case)
        for at,handler in {CHILDREN:self.children,0x1ac20c:self.sound,REMOVE_DIRECTORY:self.remove_directory,
                           0x65cea:self.clear,0x79886:self.default,0x77fce:self.configuration,
                           0x34962:self.c_string}.items():self.uc.hook_add(UC_HOOK_CODE,handler,begin=at,end=at)
    def start(self):
        super().start();self.put(PATH_TABLE+0x200,CHILDREN);self.put(PATH_TABLE+0x220,REMOVE_DIRECTORY);self.failed_path=''
    def item(self,obj):return self.file(self.path_names[obj])
    def children(self,*unused):
        obj,=self.arguments(1);item=self.item(obj)
        children=[i for i in item['children'] if self.files[i-1]['flags']&128] if item else []
        self.event(20,self.path_names[obj],len(children))
        result=self.reserve(0x20);self.put(result,self.vtables['GNList'])
        self.registries[result]=[self.path_objects[self.files[i-1]['path']] for i in children];self.finish(result)
    def is_directory(self,*unused):
        obj,=self.arguments(1);item=self.item(obj);value=bool(item and item['flags']&16)
        self.event(2,self.path_names[obj],int(value));self.finish(int(value))
    def create_directory(self,*unused):
        obj,=self.arguments(1);item=self.item(obj);value=bool(item and item['flags']&32)
        self.event(3,self.path_names[obj],int(value))
        if value:item['flags']|=16|128
        self.finish(int(value))
    def sound(self,*unused):
        obj,=self.arguments(1);item=self.item(obj);value=bool(item and item['flags']&4)
        self.event(21,self.path_names[obj],int(value));self.finish(int(value))
    def clear(self,*unused):
        table,=self.arguments(1);assert table==METADATA;self.entries.clear();self.event(22);self.finish()
    def default(self,*unused):
        name=self.files[self.case['default']-1]['path'];self.event(25,name);self.finish(self.path_objects[name])
    def configuration(self,*unused):self.finish(CONTEXT)
    def store_limit(self,*unused):
        context,value,key=self.arguments(3);assert context==CONTEXT
        if self.string_units(key)=='renderBufferDir':self.event(23,self.string_units(value));self.finish()
        else:super().store_limit()
    def remove(self,*unused):
        obj,=self.arguments(1);item=self.item(obj);value=bool(item and item['flags']&2)
        if value:item['flags']&=~(1|128)
        self.event(7,self.path_names[obj],int(value));self.failed_path=self.path_names[obj];self.finish(int(value))
    def remove_directory(self,*unused):
        obj,=self.arguments(1);item=self.item(obj);value=bool(item and item['flags']&64)
        if value:item['flags']&=~(16|128)
        self.event(24,self.path_names[obj],int(value));self.finish(int(value))
    def c_string(self,*unused):
        obj,=self.arguments(1);raw=self.string_units(obj).encode('utf-8')+b'\0';p=self.reserve(len(raw));self.uc.mem_write(p,raw);self.finish(p)
    def diagnostic(self,*unused):
        fmt,=self.arguments(1)
        if self.cbytes(fmt)==b'ETRenderCacheCtrl::deleteDirectoryContent() failed for file:%s':
            self.event(26,self.failed_path);self.finish()
        else:super().diagnostic()
    def snapshot(self):return string(self.path_names[self.word(CONTEXT+0xc)])+super().snapshot()
    def run(self):
        self.start();result=struct.pack('<i',0)+self.snapshot()
        for c in self.case['commands']:
            op,a,b,d,value,text=(c[k] for k in ['op','a','b','c','value','text']);response=struct.pack('<2i',1,1)
            if op==0:self.call(0x7ac0a,CONTEXT)
            elif op==1:self.call(0x7ac5c,CONTEXT,self.path_objects[self.files[a-1]['path']] if a else 0)
            elif op==2:self.call(0x7b112,CONTEXT)
            elif op==3:self.call(0x7b158,CONTEXT,self.path_objects[self.files[a-1]['path']])
            elif op in [4,5]:self.call(0x79ec4 if op==4 else 0x79faa,CONTEXT,FILES+a*0x100)
            elif op==6:self.users[self.files[a-1]['path']]=self.integer_object(b);response=struct.pack('<i',0)
            elif op==7:
                self.files[a-1].update(flags=b,bytes=d,date=scalar(value));response=struct.pack('<i',0)
            elif op==8:self.clock=scalar(value);response=struct.pack('<i',0)
            elif op==9:
                out=self.call(0x79d76,CONTEXT,self.make_string(text));response=struct.pack('<i',2)+(string(self.path_names[out]) if out else struct.pack('<i',-1))
            else:raise ValueError(op)
            result+=response+self.snapshot()
        return result

def compare(binary,probes,limit=None):
    runners=[(name,NativeProbe(command,timeout_seconds=60)) for name,command,_ in probes];cases=[];events=0
    for index,c in enumerate(fixtures()):
        if limit and index>=limit:break
        original=DirectoryOracle(binary,c);expected=original.run()
        for platform,native in runners:
            result=native.run(wire(c),len(expected))
            if result.returncode or result.stdout!=expected:
                at=next((i for i,(a,b) in enumerate(zip(expected,result.stdout)) if a!=b),min(len(expected),len(result.stdout)))
                raise ValueError(f'{index} {c["name"]} {platform}: exit {result.returncode}, mismatch {at}; expected {expected[max(0,at-16):at+48].hex()}, actual {result.stdout[max(0,at-16):at+48].hex()}; {result.stderr!r}')
        cases.append(dict(c,compared_bytes=len(expected),events=len(original.events),sha256=hashlib.sha256(expected).hexdigest()))
        print(f'directory {index}: matches ({c["name"]})',flush=True)
    for _,native in runners:
        checked=native.run(struct.pack('<i',0),8)
        assert checked.returncode==0 and struct.unpack('<2i',checked.stdout)==(8,1),(checked.returncode,checked.stdout,checked.stderr)
        native.close()
    return dict(checkpoint='ELA038',original_i386_sha256=SHA,sequences=len(cases),transitions=sum(len(c['commands'])+1 for c in cases),
                events=sum(c['events'] for c in cases),compared_bytes=sum(c['compared_bytes'] for c in cases),native_validation_checks=8,
                original_recursive_scan_retarget_rescan_and_recursive_manual_clear_executed=True,
                original_functions=['0x7ab46','0x7ac0a','0x7ac5c','0x7afae','0x7b112','0x786fe','0x1c5c30','0x79cf2','0x79dd8'],
                boundaries=['GN construction/references/dictionaries/lists/locks','directory snapshots and filesystem predicates/metadata/deletion',
                            'default-directory resolution','GNSoundFile recognition','preference storage and diagnostic delivery'],
                original_serialized_cache_index_read_or_write_found_in_startup_path=False,
                macos_executed=False,audio_unit_built=False,cases=cases)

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
    for name,_,destination in probes:
        destination.parent.mkdir(parents=True,exist_ok=True);destination.write_text(json.dumps(dict(report,platform=name),indent=2)+'\n')
    print(json.dumps({k:report[k] for k in ['sequences','transitions','events','compared_bytes']}))
