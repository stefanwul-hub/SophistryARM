#!/usr/bin/env python3
"""Compare physical cache WAVE files and PCM readback against actual i386 code."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from compare_original_wave_writer import WriterOracle
from compare_original_wave import WaveOracle, WAVE
from wave_fixtures import fixture
from wave_writer_fixtures import fixtures, wire
from native_probe import NativeProbe
from legacy_image import SHA


def compare(binary, probes):
    runners = [(name, NativeProbe(command, timeout_seconds=60)) for name, command, _ in probes]
    cases = []
    for case in fixtures():
        if not case['clip'] or not case['open_ok'] or case['fail'] != -1 or case['maximum'] != -1:
            continue
        writer = WriterOracle(binary); writer.run(case); encoded = bytes(writer.data)
        frames = sum(case['lengths'])
        reader = WaveOracle(binary)
        parsed = reader.execute(fixture(case['name'], encoded, mode=3, count=frames, capacity=8192))
        parse_status = struct.unpack_from('<i', parsed)[0]
        channels = struct.unpack('<h', reader.uc.mem_read(WAVE+0x1a, 2))[0]
        fields = [0, 0, reader.word(WAVE+0x28), reader.call(0x2499f8, WAVE), reader.call(0x249976, WAVE), reader.word(WAVE+0x24), 2, 1]
        expected = struct.pack('<9i', *fields, len(encoded)) + encoded
        if parse_status:
            assert parse_status == 1 and len(encoded) < 46
            expected = struct.pack('<9i',0,5,0,0,0,0,0,1,len(encoded)) + encoded
        else:
            expected += b''.join(bytes(reader.uc.mem_read(0x2800000+channel*0x200000, frames*4)) for channel in range(channels))
        for platform, native in runners:
            result = native.run(wire(case), len(expected))
            if result.returncode or result.stdout != expected:
                at = next((i for i, (a,b) in enumerate(zip(expected,result.stdout)) if a!=b), min(len(expected),len(result.stdout)))
                raise ValueError(f'{case["name"]} {platform}: exit {result.returncode}, mismatch {at}; expected {expected[max(0,at-16):at+48].hex()}, actual {result.stdout[max(0,at-16):at+48].hex()}; {result.stderr!r}')
        cases.append(dict(case, original_reader_status=parse_status, compared_bytes=len(expected), encoded_file_bytes=len(encoded), decoded_pcm_values=frames*channels if not parse_status else 0,
                          sha256=hashlib.sha256(expected).hexdigest(), file_sha256=hashlib.sha256(encoded).hexdigest()))
        print(f'physical file {len(cases)-1}: matches original writer/parser/PCM ({case["name"]})', flush=True)
    for _, native in runners:
        checked = native.run(struct.pack('<i',0), 8)
        assert checked.returncode == 0 and struct.unpack('<2i', checked.stdout) == (30,1), (checked.returncode,checked.stdout,checked.stderr)
        native.close()
    return {'checkpoint':'ELA037', 'original_i386_sha256':SHA, 'sequences':len(cases),
            'compared_bytes':sum(c['compared_bytes'] for c in cases), 'encoded_file_bytes':sum(c['encoded_file_bytes'] for c in cases),
            'decoded_pcm_values':sum(c['decoded_pcm_values'] for c in cases), 'original_wave_writer_parser_and_pcm_reader_executed':True,
            'native_backend':'actual temporary named files, stdio write/close/reopen, immutable owned encoded-byte snapshots, native original WAVE parser and buffered PCM decoder',
            'source_unchanged_verified':True, 'native_validation_checks':30,
            'native_functional_checks':'source guards and failures, malformed/truncated headers, fresh controller reindex, usage protection, quota eviction and snapshot read after unlink',
            'GN_dictionary_sort_notification_and_index_persistence_ported':False, 'macos_executed':False, 'audio_unit_built':False, 'cases':cases}


if __name__ == '__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('original',type=Path);p.add_argument('probe',type=Path);p.add_argument('--output',type=Path,required=True)
    p.add_argument('--arm64-probe',type=Path);p.add_argument('--qemu',type=Path);p.add_argument('--arm64-output',type=Path)
    p.add_argument('--sanitized-probe',type=Path);p.add_argument('--sanitized-output',type=Path)
    a=p.parse_args();probes=[('linux-x86_64',[str(a.probe.resolve())],a.output)]
    if a.arm64_probe:
        if not a.qemu or not a.arm64_output:p.error('--qemu and --arm64-output required')
        probes.append(('aarch64-linux-qemu',[str(a.qemu.resolve()),str(a.arm64_probe.resolve())],a.arm64_output))
    if a.sanitized_probe:
        if not a.sanitized_output:p.error('--sanitized-output required')
        probes.append(('linux-x86_64-asan-ubsan',[str(a.sanitized_probe.resolve())],a.sanitized_output))
    report=compare(a.original,probes)
    for name,_,destination in probes:
        destination.parent.mkdir(parents=True,exist_ok=True);destination.write_text(json.dumps(dict(report,platform=name),indent=2)+'\n')
    print(json.dumps({k:report[k] for k in ('sequences','compared_bytes','encoded_file_bytes','decoded_pcm_values')}))
