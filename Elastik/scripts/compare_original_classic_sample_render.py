#!/usr/bin/env python3
"""Compare complete offline classic renders and voice readback to real i386 DSP."""
import argparse
import hashlib
import json
from pathlib import Path
from native_probe import NativeProbe
from legacy_image import SHA
from compare_original_program_sample_transform import fixture
import struct
from compare_original_program_sample_render import RenderOracle, INPUTS, OUTPUT_BUFFERS
from compare_original_program_sample_transform import PROCESSOR, FILE
from compare_original_elastic_resampler import ResamplerOracle, FLOAT_RETURN, FLOAT_RESULT
from compare_original_elastic_frames import FramesOracle
from compare_original_elastic_fft import FftOracle
from compare_original_elastic_spectral import SpectralOracle
from compare_original_elastic_stream import StreamOracle

class RealClassicRenderOracle(RenderOracle):
    call_packed = ResamplerOracle.call_packed
    return_float = ResamplerOracle.return_float
    sine = ResamplerOracle.sine
    floor_float = ResamplerOracle.floor_float
    ceil_float = ResamplerOracle.ceil_float
    ceil_double = ResamplerOracle.ceil_double
    cosine = FftOracle.cosine
    sine_float = FftOracle.sine_float
    divide = FftOracle.divide
    move_memory = FramesOracle.move_memory
    atan2_float = FramesOracle.atan2_float
    cosine_float = SpectralOracle.cosine_float
    gestalt = StreamOracle.gestalt

    def __init__(self, binary):
        self.dsp_active = False
        self.dsp_heap = 0x1000000
        super().__init__(binary)
        self.uc.mem_map(0x1000000, 0x2000000)
        self.uc.mem_write(FLOAT_RETURN, b'\xdd\x05' + struct.pack('<I', FLOAT_RESULT) + b'\xc3')
        self.import_handlers.update({'__Znam': self.allocate, '__Znwm': self.allocate, '_malloc': self.allocate,
            '_calloc': self.calloc, '_sin': self.sine, '_cos': self.cosine, '_sinf': self.sine_float,
            '_cosf': self.cosine_float, '_floorf': self.floor_float, '_ceilf': self.ceil_float,
            '_ceil': self.ceil_double, '_div': self.divide, '_memmove': self.move_memory,
            '_atan2f': self.atan2_float, '_Gestalt': self.gestalt, '__ZdlPv': self.ignore, '__ZdaPv': self.ignore})

    def dsp_reserve(self, size):
        at = self.dsp_heap
        self.dsp_heap += (max(size, 1) + 15) & ~15
        assert self.dsp_heap < 0x3000000
        self.uc.mem_write(at, bytes(self.dsp_heap - at))
        return at

    def allocate(self, *unused):
        if not self.dsp_active: return super().allocate()
        size, = self.arguments(1)
        self.finish(self.dsp_reserve(size))

    def calloc(self):
        count, size = self.arguments(2)
        self.finish(self.dsp_reserve(count * size))

    def observe_processor(self, *unused):
        handle, frames, channels, rate, mode = self.arguments(5)
        assert handle == PROCESSOR + 0x80 and frames == 512 and channels == 2 and mode in (2, 3)
        self.processor_arguments = (rate, mode)
        self.dsp_heap = 0x1000000
        self.dsp_active = True
        self.put(PROCESSOR + 0x84, *INPUTS, *OUTPUT_BUFFERS)
        self.put(FILE + 0x14, self.channels)
        self.put(FILE + 0x20, 0x44)
        self.put(FILE + 0x24, self.source_frames)
        for addr in OUTPUT_BUFFERS:
            self.uc.mem_write(addr - 512, bytes(512 * 4 + 512))
        # Execute the real factory, adapter, constructor and all DSP methods.

    def render(self, *args):
        self.dsp_active = False
        try:
            return super().render(*args)
        finally:
            self.dsp_active = False


def cases():
    controls = ((31,2,7,0,1.0), (513,2,7,-2,0.5), (1731,1,-5,3,2.0),
                (4097,2,12,-100,0.75), (8193,2,-12,0,1.0), (4096,2,12,0,1.3))
    for mode in (1,2):
        for frames,channels,semitones,cents,factor in controls:
            yield frames,channels,mode,semitones,cents,factor
    yield 0,1,1,0,0,0.5
    yield 1,2,2,7,0,1.0
    yield 100,2,1,0,0,10.0
    yield 513,2,2,0,0,0.5


def compare(binary, probes, limit=None):
    original=RealClassicRenderOracle(binary)
    results=[]
    runners=[(name,NativeProbe(command,timeout_seconds=120)) for name,command,_ in probes]
    for index,(frames,channels,mode,semitones,cents,factor) in enumerate(cases()):
        if limit and index>=limit:break
        model=fixture('/Kit/abc120source.WAV','120',0,semitones,cents,mode,factor)
        raw=original.write_archive(model.objects)
        expected,count=original.render(raw,frames,channels,0,0,0)
        wire=struct.pack('<6i',len(raw),frames,channels,0,0,0)+raw
        for name,native in runners:
            actual=native.run(wire,len(expected))
            if actual.returncode or actual.stdout!=expected:
                offset=next((i for i,(a,b) in enumerate(zip(expected,actual.stdout)) if a!=b),None)
                debug=Path('work/ela032');debug.mkdir(parents=True,exist_ok=True)
                (debug/'mismatch-original.bin').write_bytes(expected);(debug/'mismatch-native.bin').write_bytes(actual.stdout);(debug/'mismatch-wire.bin').write_bytes(wire)
                raise ValueError(f'Case {index}, {name}: mismatch at {offset}, bytes {len(expected)}/{len(actual.stdout)}, rc {actual.returncode}, {actual.stderr!r}')
        results.append({'source_frames':frames,'channels':channels,'archived_mode':mode,
                        'processor_selector':original.processor_arguments[1],'semitones':semitones,
                        'cents':cents,'tempo_factor':factor,'rendered_frames':count,'expected_frames':struct.unpack_from('<i',expected,1)[0],
                        'length_shortfall':struct.unpack_from('<i',expected,1)[0]-count,
                        'voice_readback':count>1 and channels==2,'source_read_calls':len(original.trace)//4,
                        'write_blocks':len(original.write_sizes),'compared_bytes':len(expected),
                        'sha256':hashlib.sha256(expected).hexdigest(),'wire_hex':wire.hex()})
        print(f'case {index}, {frames} frames, {channels} channels, selector {original.processor_arguments[1]}: match, rendered {count}',flush=True)
    for name,native in runners:
        checked=native.run(struct.pack('<6i',0,0,0,0,0,0),8)
        assert checked.returncode==0 and struct.unpack('<2i',checked.stdout)==(12,1),(name,checked.returncode,checked.stdout,checked.stderr)
        native.close()
    return {'checkpoint':'ELA032','original_i386_sha256':SHA,'sequences':len(results),
            'rendered_frames':sum(c['rendered_frames'] for c in results),
            'rendered_pcm_values':sum(c['rendered_frames']*c['channels'] for c in results),
            'voice_readback_sequences':sum(c['voice_readback'] for c in results),
            'compared_bytes':sum(c['compared_bytes'] for c in results),'native_validation_checks':12,
            'real_original_factory_and_classic_DSP_executed':True,'deterministic_processor_fixture_bound':False,
            'source_PCM':'deterministic numeric signal at original file-reader boundary; source metadata and GN IO are fixtures',
            'pitch_quantization_setter':'0x290906 through original virtual slot 0x18 and factory proxy',
            'factory_selectors':[2,3],'phase_mode':'default; fixed ratios; stereo processor for mono/stereo source',
            'host_bindings':['GN object/ownership/lock runtime','source-file reader and in-memory writer','libc allocation and memory','libm and div','Gestalt ppcf -> zero'],
            'macos_executed':False,'audio_unit_built':False,'cases':results}


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('original',type=Path);p.add_argument('probe',type=Path)
    p.add_argument('--output',type=Path,required=True);p.add_argument('--platform',default='linux-x86_64')
    p.add_argument('--arm64-probe',type=Path);p.add_argument('--qemu',type=Path);p.add_argument('--arm64-output',type=Path)
    p.add_argument('--sanitized-probe',type=Path);p.add_argument('--sanitized-output',type=Path);p.add_argument('--limit',type=int)
    a=p.parse_args();probes=[(a.platform,[str(a.probe.resolve())],a.output)]
    if a.arm64_probe:
        if not a.qemu or not a.arm64_output:p.error('--qemu and --arm64-output required')
        probes.append(('aarch64-linux-qemu',[str(a.qemu.resolve()),str(a.arm64_probe.resolve())],a.arm64_output))
    if a.sanitized_probe:
        if not a.sanitized_output:p.error('--sanitized-output required')
        probes.append(('linux-x86_64-asan-ubsan',[str(a.sanitized_probe.resolve())],a.sanitized_output))
    result=compare(a.original,probes,a.limit)
    for name,_,destination in probes:
        destination.parent.mkdir(parents=True,exist_ok=True);destination.write_text(json.dumps(dict(result,platform=name),indent=2)+'\n')
    print(json.dumps({k:result[k] for k in ('sequences','rendered_frames','voice_readback_sequences','compared_bytes')}))
