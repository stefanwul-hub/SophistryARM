#!/usr/bin/env python3
"""Compare original cache-key text, tempo formatting and cached getter state."""
import argparse
import hashlib
import json
from legacy_image import SHA
from native_probe import NativeProbe
from render_cache_key_fixtures import config,fixtures,wire
from compare_original_elastic_resampler import ResamplerOracle, FLOAT_RETURN, FLOAT_RESULT
import ctypes,struct
import locale
from pathlib import Path
from compare_original_program_sample_transform import TransformOracle,fixture
from original_keyed_state_oracle import NO_ACTION
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP

class KeyOracle(TransformOracle):
    def __init__(self,binary):
        super().__init__(binary)
        self.import_handlers['_sprintf']=self.sprintf
        self.import_handlers['_vsprintf']=self.vsprintf
        self.import_handlers['_strchr']=self.strchr
        self.uc.mem_write(FLOAT_RETURN,b'\xdd\x05'+struct.pack('<I',FLOAT_RESULT)+b'\xc3')
        for address,handler in {0x70924:self.zero,0x70ac6:self.preference,0xacbb0:self.identity,0x3d1b4:self.replace_string,0x14a5d8:self.file_tempo_result}.items():
            self.uc.hook_add(UC_HOOK_CODE,handler,begin=address,end=address)
        self.put(0x3d4048,0x539100)
        self.uc.mem_write(0x3d404c,b'\0')
        assert locale.localeconv()['decimal_point']=='.'
        self.libc=ctypes.CDLL(None)
        self.libc.snprintf.restype=ctypes.c_int

    # Let the original encoding-0 conversion handle Unicode comparisons.
    def c_string(self,*unused):pass

    def string(self,raw):
        p=super().string(raw)
        if hasattr(self,'object_types'):self.object_types[p]='GNString'
        return p

    def string_units(self,obj):
        if not obj:return ''
        if self.word(obj+0x14)==-1 and not self.word(obj+0xc):return ''
        return super().string_units(obj)

    def assign_string(self,*unused):
        obj,source=self.arguments(2)
        self.set_string(obj,self.string_units(obj)+self.string_units(source))
        self.finish(obj)

    def object_descriptor(self,*unused):
        obj,=self.arguments(1)
        if obj not in self.object_types:
            vtable=self.word(obj)
            if vtable in (0x36ec68,self.vtables['GNString']):self.object_types[obj]='GNString'
            else:raise ValueError(('descriptor',hex(obj),hex(vtable)))
        super().object_descriptor()

    def zero(self,*unused):self.finish()

    return_float=ResamplerOracle.return_float

    def file_tempo_result(self,*unused):self.return_float(self.file_tempo)

    def preference(self,*unused):
        _,key=self.arguments(2);assert self.string_units(key)=='DecimalSeparator'
        self.finish(self.decimal)

    def replace_string(self,*unused):
        obj,old,new=self.arguments(3)
        self.set_string(obj,self.string_units(obj).replace(self.string_units(old),self.string_units(new)))
        self.finish(obj)


    def cbytes(self,p):return bytes(self.uc.mem_read(p,4096)).split(b'\0',1)[0]

    def make_string(self,text):
        if text.isascii():return self.string(text.encode('ascii'))
        p=self.reserve(32);self.put(p,self.vtables['GNString']);self.object_types[p]='GNString';self.set_string(p,text);return p

    def format_number(self,*unused):
        words=self.arguments(9);fmt=self.cbytes(words[0]);args=iter(words[1:]);result='';i=0
        while i<len(fmt):
            if fmt[i]!=37:result+=chr(fmt[i]);i+=1;continue
            tag=chr(fmt[i+1]);v=next(args);i+=2
            if tag=='@':result+=self.string_units(v) if v else '(null)'
            elif tag in 'di':result+=str(v if v<0x80000000 else v-0x100000000)
            elif tag=='s':result+=self.cbytes(v).decode('ascii')
            else:raise ValueError((fmt,tag))
        self.finish(self.make_string(result))

    def sprintf(self):
        dest,fmt,low,high=self.arguments(4)
        f=self.cbytes(fmt);value=struct.unpack('<d',struct.pack('<2I',low,high))[0]
        assert f in tuple(f'%0.{i}f'.encode() for i in range(7))
        out=ctypes.create_string_buffer(256)
        count=self.libc.snprintf(out,ctypes.c_size_t(256),ctypes.c_char_p(f),ctypes.c_double(value))
        assert 0<=count<256
        self.uc.mem_write(dest,out.raw[:count+1]);self.finish(count)

    def vsprintf(self):
        dest,fmt,args=self.arguments(3);f=self.cbytes(fmt);pieces=[];offset=0;i=0
        while i<len(f):
            if f[i]!=37:pieces.append(bytes([f[i]]));i+=1;continue
            tag=chr(f[i+1]);i+=2
            if tag=='%':pieces.append(b'%');continue
            value=self.word(args+offset)&0xffffffff;offset+=4
            if tag=='s':pieces.append(self.cbytes(value))
            elif tag in 'di':pieces.append(str(value if value<0x80000000 else value-0x100000000).encode())
            else:raise ValueError(('vsprintf',f,tag))
        result=b''.join(pieces);self.uc.mem_write(dest,result+b'\0');self.finish(len(result))

    def strchr(self):
        text,character=self.arguments(2);where=self.cbytes(text).find(bytes([character&255]));self.finish(0 if where<0 else text+where)

    def observe_render_branch(self,*unused):self.render_requested=True

    def start(self):
        f=fixture('/Kit/abc120source.WAV','120',0,7,0,1,1.0)
        raw=self.write_archive(f.objects)
        from inspect_state_archive import inspect_header
        order,_=self.load_keyed(raw,inspect_header(raw),3);self.program=order[0]
        self.call(0x160ba8,self.program)
        self.mapping=self.registries[self.word(self.program+0x1c)][0]
        self.put(0x3d47a0,0)

    def query(self,p):
        self.file_tempo=p['file_tempo']
        self.decimal=self.make_string(p['separator'])
        self.uc.mem_write(self.program+0x10,struct.pack('<d',p['target_tempo']))
        self.put(self.program+0x30,p['algorithm'])
        self.put(self.mapping+0x24,self.make_string(p['path']),self.make_string(p['bank']))
        self.put(self.mapping+0x50,p['semitones'],p['cents'])
        self.put(self.mapping+0x78,self.program if p['attached'] else 0)
        self.put(self.mapping+0x84,p['mode'],0x3f800000)
        if p['clear']:self.put(self.mapping+0x9c,0)
        before=self.word(self.mapping+0x9c)
        result=self.call(0x14b680,self.mapping)
        text=self.string_units(result) if result else None
        raw=b'' if text is None else text.encode('utf-16-le','surrogatepass')
        return struct.pack('<3i',-1 if text is None else len(raw)//2,int(bool(before)),int(bool(self.word(self.mapping+0x9c))))+raw


def compare(binary,probes,limit=None):
    cases=[]
    runners=[(name,NativeProbe(command,timeout_seconds=60)) for name,command,_ in probes]
    for index,sequence in enumerate(fixtures()):
        if limit and index>=limit:break
        original=KeyOracle(binary);original.start()
        expected=b''.join(original.query(p) for p in sequence)
        data=wire(sequence)
        for name,native in runners:
            actual=native.run(data,len(expected))
            if actual.returncode or actual.stdout!=expected:
                raise ValueError(f'Case {index}, {name}: {sequence}, exit {actual.returncode}, expected {expected!r}, got {actual.stdout!r}, {actual.stderr!r}')
        cases.append({'inputs':sequence,'queries':len(sequence),'compared_bytes':len(expected),'sha256':hashlib.sha256(expected).hexdigest()})
        print(f'cache key {index}: matches {len(sequence)} queries',flush=True)
    for _,native in runners:
        result=native.run(struct.pack('<i',0),8)
        assert result.returncode==0 and struct.unpack('<2i',result.stdout)==(7,1),(result.returncode,result.stdout,result.stderr)
        native.close()
    return {'checkpoint':'ELA033','original_i386_sha256':SHA,'sequences':len(cases),
            'queries':sum(c['queries'] for c in cases),'compared_bytes':sum(c['compared_bytes'] for c in cases),
            'original_key_builder_and_number_formatter_and_path_helpers_executed':True,
            'formatter_printf_binding':'host libc snprintf, C numeric locale, fixed precision literal',
            'GN_runtime_bindings':['allocation and references','UTF16 string storage append/replace/interpolation','program and mapping model storage','supplied file tempo and decimal separator preference'],
            'native_validation_checks':7,'fresh_reference_VM_per_sequence':True,'audio_unit_built':False,'cases':cases}


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('original',type=Path);p.add_argument('probe',type=Path);p.add_argument('--output',type=Path,required=True)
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
        destination.parent.mkdir(parents=True,exist_ok=True);destination.write_text(json.dumps(dict(report,platform=name),indent=2,ensure_ascii=False)+'\n')
    print(json.dumps({k:report[k] for k in ('sequences','queries','compared_bytes')}))
