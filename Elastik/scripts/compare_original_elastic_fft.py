#!/usr/bin/env python3
"""Compare Elastik's real FFT kernels and constructor-generated twiddle tables."""

import argparse
import hashlib
import json
import math
import struct
from pathlib import Path

from compare_original_elastic_resampler import ResamplerOracle
from legacy_image import SHA
from native_probe import NativeProbe
from unicorn.x86_const import UC_X86_REG_EDX

OBJECT, SAMPLES = 0x540000, 0x600010


def float32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


class FftOracle(ResamplerOracle):
    def __init__(self, binary):
        super().__init__(binary)
        self.import_handlers.update({'_malloc': self.allocate, '_cos': self.cosine,
                                     '_sinf': self.sine_float, '_div': self.divide})

    def cosine(self):
        low, high = self.arguments(2)
        value, = struct.unpack('<d', struct.pack('<II', low, high))
        self.return_float(math.cos(value))

    def sine_float(self):
        word, = self.arguments(1)
        value, = struct.unpack('<f', struct.pack('<I', word))
        self.return_float(float32(math.sin(value)))

    def divide(self):
        numerator, denominator = self.arguments(2)
        assert numerator < 0x80000000 and 0 < denominator < 0x80000000
        quotient, remainder = divmod(numerator, denominator)
        self.uc.reg_write(UC_X86_REG_EDX, remainder)
        self.finish(quotient)

    def initialize(self, frames):
        self.heap = 0x1000000
        self.uc.mem_write(OBJECT, bytes(0x9000))
        if frames >= 16:
            # Execute the complete original classic-core constructor, including
            # its trigonometric table generation. No table bytes are injected.
            assert self.call_packed(0x2ac034, struct.pack('<6IfI', OBJECT, frames // 2, frames // 2,
                                                        frames // 4, frames // 4, 2, 100.0, 1)) == 0
            self.sine = self.word(OBJECT + 0x810)
            self.cosine = self.word(OBJECT + 0x814)
            table_bytes = (frames // 8 - 1) * 8
            return (struct.pack('<i', table_bytes // 4) + self.uc.mem_read(self.sine, table_bytes) +
                    self.uc.mem_read(self.cosine, table_bytes))
        # Small radix endpoints never read the twiddle pointers. The core does
        # not construct these plans, so only the isolated kernels are tested.
        self.sine = self.cosine = 0
        return struct.pack('<i', 0)

    def transform(self, frames, mode, data):
        guard = struct.pack('<f', 0.125)
        self.uc.mem_write(SAMPLES - 4, guard + data + guard)
        if mode != 1:
            self.call(0x2b9f1e, SAMPLES, frames, 0, self.sine, self.cosine)
        if mode != 0:
            self.call(0x2ba80c, SAMPLES, frames, 0, self.sine, self.cosine)
        return bytes(self.uc.mem_read(SAMPLES - 4, (frames + 2) * 4))


def signal(pattern, frames):
    if pattern == 0:
        values = [0.0] * frames
    elif pattern == 1:
        values = [0.5] + [0.0] * (frames - 1)
    elif pattern == 2:
        values = [0.0] * (frames - 1) + [-0.75]
    elif pattern == 3:
        values = [0.375] * frames
    elif pattern == 4:
        values = [0.25 if index & 1 else -0.25 for index in range(frames)]
    elif pattern == 5:
        values = [((index * 73 + index * index * 1009) % 32768 - 16384) / 32768 for index in range(frames)]
    elif pattern == 6:
        values = [math.sin(index * (2.0 * math.pi * 3.0 / frames)) * 0.375 for index in range(frames)]
    else:
        values = [((index * 1117) % 511 - 255) * 2.0 ** ((index % 13) - 15) for index in range(frames)]
    return struct.pack('<' + 'f' * frames, *values)


def compare(binary, probe, prefix, platform):
    oracle = FftOracle(binary)
    native = NativeProbe(prefix + [str(probe.resolve())], persistent=False, timeout_seconds=30)
    cases = []
    try:
        for exponent in range(1, 17):
            frames = 1 << exponent
            tables = oracle.initialize(frames)
            expected = bytearray(tables)
            wire = struct.pack('<2i', frames, 24)
            for pattern in range(8):
                data = signal(pattern, frames)
                for mode in range(3):
                    result = oracle.transform(frames, mode, data)
                    wire += struct.pack('<i', mode) + data
                    expected.extend(result)
                    cases.append({'frames': frames, 'pattern': pattern, 'mode': ('forward', 'inverse', 'roundtrip')[mode],
                                  'compared_bytes': len(result), 'sha256': hashlib.sha256(result).hexdigest()})
            actual = native.run(wire, len(expected))
            if actual.returncode or actual.stdout != expected:
                offset = next((i for i, (a, b) in enumerate(zip(expected, actual.stdout)) if a != b), None)
                at = max(0, (offset or 0) - 12)
                raise ValueError(f'FFT {frames}: mismatch at {offset}: '
                                 f'{expected[at:at+48].hex()} vs {actual.stdout[at:at+48].hex()}, '
                                 f'{len(expected)} vs {len(actual.stdout)} bytes {actual.stderr!r}')
            print(f'FFT {frames}: 24 transforms and tables match', flush=True)
        checked = native.run(struct.pack('<2i', 0, 0), 180)
        assert checked.returncode == 0 and len(checked.stdout) == 180
        assert struct.unpack_from('<13i', checked.stdout) == (0,) * 8 + (16,) + (0,) * 4
        assert checked.stdout[52:116] == struct.pack('<16f', 0.375, *([0.0] * 15))
        roundtrip = oracle.initialize(16)
        del roundtrip
        assert checked.stdout[116:180] == oracle.transform(16, 2, checked.stdout[52:116])[4:-4]
    finally:
        native.close()
    return {'checkpoint': 'ELA028', 'platform': platform, 'original_i386_sha256': SHA,
            'plans': 16, 'sequences': len(cases), 'transform_calls': 512,
            'transformed_float_values': sum(case['frames'] * (2 if case['mode'] == 'roundtrip' else 1) for case in cases),
            'compared_bytes': sum(case['compared_bytes'] for case in cases),
            'twiddle_table_compared_bytes': sum(max(0, (1 << exponent) // 8 - 1) * 16 for exponent in range(1, 17)),
            'original_functions': ['0x2ac034', '0x2b9f1e', '0x2ba80c'],
            'host_bindings': ['malloc', 'memset', 'div', 'sin and cos', 'sinf'],
            'fft_executed_from_original_machine_code': True,
            'constructor_twiddle_tables_injected': False,
            'native_validation_checks': 12,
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
    print(json.dumps({k: report[k] for k in ('plans', 'sequences', 'compared_bytes', 'platform')}))
