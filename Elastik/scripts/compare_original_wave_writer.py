#!/usr/bin/env python3
"""Compare GNWaveWriter headers, conversion, patches, clipping and write failures."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from legacy_image import SHA
from native_probe import NativeProbe
from original_cache_oracle import OriginalCacheOracle,STACK,RETURN
from wave_writer_fixtures import fixtures,pattern,wire
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX,UC_X86_REG_EIP,UC_X86_REG_ESP,UC_X86_REG_EFLAGS,UC_X86_REG_MXCSR

WRITER,PATH,PATH_TABLE,FILE,FILE_TABLE = 0x540000,0x550000,0x551000,0x552000,0x553000
AUDIO,INPUT = 0x554000,0x600000
OPEN,WRITE,SEEK,CLOSE,IDENTITY = 0x500d00,0x500d10,0x500d20,0x500d30,0x500d40
CAPTURE,RESULT = 0x503260,0x503400


class WriterOracle(OriginalCacheOracle):
    def __init__(self,binary):
        super().__init__(binary)
        self.uc.mem_map(0x1000000,0x1000000)
        self.import_handlers.update({'__Znwm':self.allocate,'_malloc':self.allocate,'_free':self.ignore})
        for address,fn in {0x2dc66:self.identity,0x2dfa6:self.identity,0xaecc:self.allocate,0xb122:self.ignore,
                           0x33b90:self.string,0xbf34:self.exception,0xbfd6:self.exception,
                           OPEN:self.open,WRITE:self.write,SEEK:self.seek,CLOSE:self.close,IDENTITY:self.identity}.items():
            self.uc.hook_add(UC_HOOK_CODE,fn,begin=address,end=address)
        self.put(PATH,PATH_TABLE);self.put(PATH_TABLE+0x24c,OPEN)
        self.put(FILE,FILE_TABLE);self.put(FILE_TABLE+0x40,IDENTITY,IDENTITY)
        self.put(FILE_TABLE+0x1a4,CLOSE);self.put(FILE_TABLE+0x1b0,WRITE);self.put(FILE_TABLE+0x1c0,SEEK)
        self.uc.mem_write(CAPTURE,b'\xff\x74\x24\x08\xff\x54\x24\x08\x83\xc4\x04\xdd\x1d'+struct.pack('<I',RESULT)+b'\xc3')
        self.data=bytearray();self.position=0;self.events=[];self.closed=False;self.writes=0;self.heap=0x1000000

    def call_packed(self,address,packed):
        self.error=0;self.uc.mem_write(STACK,struct.pack('<I',RETURN)+packed)
        self.uc.reg_write(UC_X86_REG_ESP,STACK);self.uc.reg_write(UC_X86_REG_EFLAGS,2);self.uc.reg_write(UC_X86_REG_MXCSR,0x1f80)
        self.uc.emu_start(address,RETURN,count=100000000)
        assert self.error or self.uc.reg_read(UC_X86_REG_EIP)==RETURN,hex(address)
        return self.error

    def allocate(self,*unused):
        count,=self.arguments(1);out=self.heap;self.heap+=(max(count,1)+15)&~15
        assert self.heap<0x2000000
        self.uc.mem_write(out,bytes(max(count,1)));self.finish(out)

    def identity(self,*unused):obj,=self.arguments(1);self.finish(obj)
    def ignore(self,*unused):self.finish()
    def cbytes(self,p):return bytes(self.uc.mem_read(p,256)).split(b'\0',1)[0]
    def string(self,*unused):literal,=self.arguments(1);self.finish(literal)
    def exception(self,*unused):
        name,=self.arguments(1);text=self.cbytes(name)
        self.error={b'GNSoundFileCannotOpenFileException':3,b'GNSoundFileCannotWriteFileException':4,b'GNSoundFileFormatNotSupportedException':2}.get(text)
        assert self.error,text
        self.uc.emu_stop()

    def open(self,*unused):
        path,=self.arguments(1);assert path==PATH
        self.events.append([0,0,int(self.case['open_ok']),0,0]);self.finish(FILE if self.case['open_ok'] else 0)
    def write(self,*unused):
        obj,data,count=self.arguments(3);assert obj==FILE
        actual=count if self.case['maximum']<0 else min(count,self.case['maximum'])
        forced=self.writes==self.case['fail'];self.writes+=1
        if forced:actual=min(actual,self.case['partial'])
        ok=not forced and actual==count
        self.events.append([1,self.position,count,actual,int(ok)])
        if actual:
            end=self.position+actual
            if end>len(self.data):self.data.extend(bytes(end-len(self.data)))
            self.data[self.position:end]=self.uc.mem_read(data,actual)
        self.position+=actual;self.finish(int(ok))
    def seek(self,*unused):
        obj,at=self.arguments(2);assert obj==FILE
        self.events.append([2,at,0,0,0]);self.position=at;self.finish()
    def close(self,*unused):
        obj,=self.arguments(1);assert obj==FILE
        self.events.append([3,self.position,0,0,0]);self.closed=True;self.finish()

    def run(self,case):
        self.case=case;channels=case['channels']&255 if case['channels']&0x100 else case['channels']
        self.call(0x249fea,WRITER)
        args=struct.pack('<4Id2I',WRITER,PATH,2,case['channels'],case['rate'],case['format'],0)
        opened=self.call_packed(0x24a18a,args);active=opened==0
        statuses=[];mutations=b''
        for block,frames in enumerate(case['lengths']):
            for channel in range(channels):
                data=b''.join(struct.pack('<I',pattern(case['profile'],channel,i,block)) for i in range(frames))
                self.uc.mem_write(INPUT+channel*0x5000,data or b'\0\0\0\0')
                self.put(AUDIO+channel*4,INPUT+channel*0x5000)
            status=-1
            if active:
                if case['clip']:
                    assert self.call(CAPTURE,0x1626d4,case['format'])==0
                    maximum=struct.unpack('<d',self.uc.mem_read(RESULT,8))[0]
                    bits=struct.unpack('<I',struct.pack('<f',maximum))[0]
                    for channel in range(channels):assert self.call(0x161620,INPUT+channel*0x5000,frames,1,bits)==0
                status=self.call(0x24a516,WRITER,AUDIO,frames);active=status==0
            statuses.append(status)
            for channel in range(channels):mutations+=bytes(self.uc.mem_read(INPUT+channel*0x5000,frames*4))
        assert self.call(0x24c486,WRITER)==0;assert self.call(0x24c486,WRITER)==0
        short=lambda at:struct.unpack('<h',self.uc.mem_read(at,2))[0]
        fields=[int(bool(self.word(WRITER+0xc))),self.word(WRITER+0x20),self.word(WRITER+0x30),short(WRITER+0x12),
                self.word(WRITER+0x1c),self.word(WRITER+0x18),short(WRITER+0x16),int(self.closed)]
        result=struct.pack('<Bi',opened,len(statuses))+struct.pack('<'+'i'*len(statuses),*statuses)+struct.pack('<8i',*fields)
        result+=struct.pack('<i',len(mutations)//4)+mutations+struct.pack('<i',len(self.data))+self.data
        result+=struct.pack('<i',len(self.events))+b''.join(struct.pack('<5i',*event) for event in self.events)
        return bytes(result)


def compare(binary,probes,limit=None):
    runners=[(name,NativeProbe(command,timeout_seconds=60)) for name,command,_ in probes];cases=[]
    for index,case in enumerate(fixtures()):
        if limit and index>=limit:break
        original=WriterOracle(binary);expected=original.run(case)
        for platform,native in runners:
            actual=native.run(wire(case),len(expected))
            if actual.returncode or actual.stdout!=expected:
                at=next((i for i,(x,y) in enumerate(zip(expected,actual.stdout)) if x!=y),min(len(expected),len(actual.stdout)))
                raise ValueError(f'{index} {case["name"]} {platform}: exit {actual.returncode}, mismatch byte {at}; '
                                 f'expected {expected[max(0,at-16):at+64].hex()}, got {actual.stdout[max(0,at-16):at+64].hex()}, {actual.stderr!r}')
        cases.append(dict(case,compared_bytes=len(expected),encoded_file_bytes=len(original.data),write_calls=original.writes,
                          sha256=hashlib.sha256(expected).hexdigest(),file_sha256=hashlib.sha256(original.data).hexdigest()))
        print(f'wave writer {index}: matches ({case["name"]})',flush=True)
    for _,native in runners:
        checked=native.run(struct.pack('<i',0),8)
        assert checked.returncode==0 and struct.unpack('<2i',checked.stdout)==(15,1),(checked.returncode,checked.stdout,checked.stderr)
        native.close()
    return {'checkpoint':'ELA037','original_i386_sha256':SHA,'sequences':len(cases),
            'compared_bytes':sum(c['compared_bytes'] for c in cases),'encoded_file_bytes':sum(c['encoded_file_bytes'] for c in cases),
            'original_wave_writer_and_sample_conversion_executed':True,'original_clipping_helpers_executed':True,
            'original_functions':['0x249fea','0x24a18a','0x24a516','0x24c486','0x161584','0x1618f6','0x1619b0','0x1626d4','0x161620','0x1805f2','0x1806b2'],
            'native_byte_sink':'actual std::tmpfile, with recorded primitive operations and optional injected short/failing writes',
            'reference_boundaries':['GN construction/references/allocation','path opening and byte IO','exception delivery mapped to status'],
            'scope':'metadata-free WAVE used by the offline render factory; supported formats 0x10..0x13 and 0x40..0x45; 1..8 channels; positive finite int32 rate',
            'native_validation_checks':15,'macos_executed':False,'audio_unit_built':False,'cases':cases}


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
    print(json.dumps({k:report[k] for k in ('sequences','compared_bytes','encoded_file_bytes')}))
