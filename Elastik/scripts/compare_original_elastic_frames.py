#!/usr/bin/env python3
"""Compare classic elastic analysis framing, real FFT and inverse overlap-add."""

import argparse
import hashlib
import json
import math
import struct
from pathlib import Path

from compare_original_elastic_fft import FftOracle, float32, signal
from legacy_image import SHA
from native_probe import NativeProbe

OBJECT, SAMPLES, OUTPUT = 0x540000, 0x600010, 0x650000
INPUT_POINTERS, OUTPUT_POINTERS = 0x570000, 0x570100


class FramesOracle(FftOracle):
    def __init__(self, binary):
        super().__init__(binary)
        self.import_handlers.update({'_memmove': self.move_memory, '_atan2f': self.atan2_float})

    def move_memory(self):
        destination, source, count = self.arguments(3)
        if count:
            self.uc.mem_write(destination, bytes(self.uc.mem_read(source, count)))
        self.finish(destination)

    def atan2_float(self):
        words = self.arguments(2)
        y, x = struct.unpack('<2f', struct.pack('<2I', *words))
        self.return_float(float32(math.atan2(y, x)))

    def configure(self, window, input_hop, output_hop, channels):
        self.heap = 0x1000000
        self.uc.mem_write(OBJECT, bytes(0x9000))
        assert self.call_packed(0x2ac034, struct.pack('<6IfI', OBJECT, window, window,
                                                    input_hop, output_hop, 2, 100.0, channels)) == 0
        self.put(INPUT_POINTERS, *([SAMPLES] * channels))
        self.put(OUTPUT_POINTERS, *([OUTPUT] * channels))
        return (bytes(self.uc.mem_read(self.word(OBJECT + 0x80c), window * 4)) +
                bytes(self.uc.mem_read(self.word(OBJECT + 0x804), output_hop * 4)))

    def block(self, channel, window, input_hop, output_hop, data, synthesis):
        self.uc.mem_write(SAMPLES, data)
        self.call(0x2ad7ea, OBJECT, INPUT_POINTERS, OUTPUT_POINTERS, channel * 5)
        spectrum = bytes(self.uc.mem_read(self.word(OBJECT + 0x348 + channel * 4), window * 8))
        # Stage 1 performs the original memmove of the analysis history. Its
        # phase calculations also execute, but are not consumed by this corpus.
        self.call(0x2ad7ea, OBJECT, INPUT_POINTERS, OUTPUT_POINTERS, channel * 5 + 1)
        history = bytes(self.uc.mem_read(self.word(OBJECT + 0x4d0 + channel * 4), window * 8))
        self.uc.mem_write(self.word(OBJECT + 0x408 + channel * 4), synthesis if synthesis is not None else spectrum)
        # Spectral modification stages 2 and 3 are deliberately outside this
        # frame-stage comparison. The inverse receives an explicit spectrum.
        self.call(0x2ad7ea, OBJECT, INPUT_POINTERS, OUTPUT_POINTERS, channel * 5 + 4)
        output = bytes(self.uc.mem_read(OUTPUT, output_hop * 4))
        overlap = bytes(self.uc.mem_read(self.word(OBJECT + 0x590 + channel * 4), window * 4))
        return spectrum + history + output + overlap


def compare(binary, probe, prefix, platform):
    oracle = FramesOracle(binary)
    native = NativeProbe(prefix + [str(probe.resolve())], persistent=False, timeout_seconds=60)
    cases = []
    blocks = 10
    try:
        for window in (16, 64, 256, 1024, 2048, 4096, 8192, 16384, 32768):
            shapes = ((window // 2, window // 2, 1),
                      (window // 4, max(2, window // 3 & ~1), 2),
                      (max(1, window // 32), window // 8, 2))
            for input_hop, output_hop, channels in shapes:
                expected = bytearray(oracle.configure(window, input_hop, output_hop, channels))
                wire = bytearray(struct.pack('<5i', window, input_hop, output_hop, channels, blocks))
                for block in range(blocks):
                    reset = block in (3, 7)
                    mode = int(block % 3 == 2)
                    if reset:
                        oracle.configure(window, input_hop, output_hop, channels)
                    wire.extend(struct.pack('<2i', mode, int(reset)))
                    for channel in range(channels):
                        data = signal((block + channel) % 8, input_hop)
                        synthesis = signal((block + 3 + channel) % 8, window * 2) if mode else None
                        wire.extend(data)
                        if synthesis is not None:
                            wire.extend(synthesis)
                        expected.extend(oracle.block(channel, window, input_hop, output_hop, data, synthesis))
                actual = native.run(bytes(wire), len(expected))
                if actual.returncode or actual.stdout != expected:
                    offset = next((i for i, (a, b) in enumerate(zip(expected, actual.stdout)) if a != b), None)
                    at = max(0, (offset or 0) - 12)
                    raise ValueError(f'window {window}, hops {input_hop}/{output_hop}, channels {channels}: '
                                     f'mismatch at {offset}, {expected[at:at+48].hex()} vs {actual.stdout[at:at+48].hex()}, '
                                     f'{len(expected)} vs {len(actual.stdout)} bytes {actual.stderr!r}')
                cases.append({'window': window, 'input_hop': input_hop, 'output_hop': output_hop,
                              'channels': channels, 'blocks': blocks, 'channel_blocks': blocks * channels,
                              'output_pcm_values': blocks * channels * output_hop,
                              'compared_bytes': len(expected), 'sha256': hashlib.sha256(expected).hexdigest()})
                print(f'window {window}, hops {input_hop}/{output_hop}, channels {channels}: match', flush=True)
        checked = native.run(struct.pack('<5i', 0, 0, 0, 0, 0), 8)
        assert checked.returncode == 0 and struct.unpack('<2i', checked.stdout) == (13, 1)
    finally:
        native.close()
    return {'checkpoint': 'ELA028', 'platform': platform, 'original_i386_sha256': SHA,
            'sequences': len(cases), 'blocks': sum(case['blocks'] for case in cases),
            'channel_blocks': sum(case['channel_blocks'] for case in cases),
            'output_pcm_values': sum(case['output_pcm_values'] for case in cases),
            'compared_bytes': sum(case['compared_bytes'] for case in cases),
            'original_functions': ['0x2ac034', '0x2ad7ea stages 0, 1, 4', '0x2b9f1e', '0x2ba80c'],
            'host_bindings': ['malloc', 'memset', 'memcpy and memmove', 'div', 'sin and cos', 'sinf, atan2f and floorf'],
            'fft_and_frame_pcm_executed_from_original_machine_code': True,
            'synthesis_spectrum': 'unchanged analysis FFT or explicit deterministic packed spectrum',
            'spectral_modification_stages_2_and_3_tested': False,
            'native_validation_checks': 13,
            'full_elastic_processor_ported': False, 'audio_unit_built': False, 'cases': cases}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('original', type=Path)
    parser.add_argument('probe', type=Path)
    parser.add_argument('--runner-prefix', action='append', default=[])
    parser.add_argument('--platform', required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    report = compare(args.original, args.probe, args.runner_prefix, args.platform)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({k: report[k] for k in ('sequences', 'channel_blocks', 'output_pcm_values', 'compared_bytes', 'platform')}))
