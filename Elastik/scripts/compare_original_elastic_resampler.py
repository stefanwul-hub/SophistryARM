#!/usr/bin/env python3
"""Compare the original elastic processor's float resampler, tables and state."""

import argparse
import hashlib
import itertools
import json
import math
import struct
from pathlib import Path

from legacy_image import SHA
from native_probe import NativeProbe
from original_cache_oracle import OriginalCacheOracle, STACK, RETURN
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX, UC_X86_REG_EFLAGS, UC_X86_REG_MXCSR

OBJECT, INPUT, OUTPUT = 0x540000, 0x600000, 0x650000
FLOAT_RETURN, FLOAT_RESULT = 0x503600, 0x503700
SNAPSHOT_FIELDS = (8, 0xc, 0x10, 0x14, 0x18, 0x1c, 0x24, 0x2c, 0x3c)


class ResamplerOracle(OriginalCacheOracle):
    def __init__(self, binary):
        super().__init__(binary)
        self.uc.mem_map(0x1000000, 0x2000000)
        self.uc.mem_write(FLOAT_RETURN, b'\xdd\x05' + struct.pack('<I', FLOAT_RESULT) + b'\xc3')
        self.import_handlers.update({
            '__Znam': self.allocate, '__Znwm': self.allocate, '_calloc': self.calloc,
            '_sin': self.sine, '_floorf': self.floor_float, '_ceilf': self.ceil_float, '_ceil': self.ceil_double,
        })

    def call_packed(self, address, packed):
        self.uc.mem_write(STACK, struct.pack('<I', RETURN) + packed)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_EFLAGS, 2)
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1f80)
        self.uc.emu_start(address, RETURN, count=100000000)
        assert self.uc.reg_read(UC_X86_REG_EIP) == RETURN, hex(address)
        word = self.uc.reg_read(UC_X86_REG_EAX)
        return word - 0x100000000 if word & 0x80000000 else word

    def reserve(self, count):
        start = self.heap
        self.heap += (max(count, 1) + 15) & ~15
        assert self.heap < 0x3000000
        self.uc.mem_write(start, bytes(self.heap - start))
        return start

    def allocate(self):
        size, = self.arguments(1)
        self.finish(self.reserve(size))

    def calloc(self):
        count, size = self.arguments(2)
        self.finish(self.reserve(count * size))

    def return_float(self, result):
        self.uc.mem_write(FLOAT_RESULT, struct.pack('<d', result))
        self.uc.reg_write(UC_X86_REG_EIP, FLOAT_RETURN)

    def sine(self):
        low, high = self.arguments(2)
        value, = struct.unpack('<d', struct.pack('<II', low, high))
        self.return_float(math.sin(value))

    def floor_float(self):
        word, = self.arguments(1)
        value, = struct.unpack('<f', struct.pack('<I', word))
        self.return_float(float(math.floor(value)))

    def ceil_float(self):
        word, = self.arguments(1)
        value, = struct.unpack('<f', struct.pack('<I', word))
        self.return_float(float(math.ceil(value)))

    def ceil_double(self):
        low, high = self.arguments(2)
        value, = struct.unpack('<d', struct.pack('<II', low, high))
        self.return_float(float(math.ceil(value)))

    def snapshot(self):
        return (struct.pack('<9i', *(self.word(OBJECT + offset) for offset in SNAPSHOT_FIELDS)) +
                bytes(self.uc.mem_read(OBJECT + 0x48, 8)))

    def run(self, quality, capacity, channels, commands):
        self.heap = 0x1000000
        self.uc.mem_write(OBJECT, bytes(0x100))
        self.call(0x2a7444, OBJECT, quality, capacity, channels, 0)
        count = self.word(OBJECT + 4)
        table = bytes(self.uc.mem_read(self.word(OBJECT + 0x54), count * 4))
        differences = bytes(self.uc.mem_read(self.word(OBJECT + 0x58), count * 4))
        out = bytearray(self.uc.mem_read(OBJECT + 0x40, 4)) + struct.pack('<i', count) + table + differences + self.snapshot()
        frames_out = 0
        for command, frames, requested, input_scale, output_scale, pcm in commands:
            if command == 1:
                self.call(0x2a661e, OBJECT)
            needed = self.call_packed(0x2955f0, struct.pack('<2I2f', OBJECT, requested, input_scale, output_scale))
            rendered = 0
            if command == 0:
                if pcm:
                    self.uc.mem_write(INPUT, pcm)
                self.uc.mem_write(OUTPUT, struct.pack('<f', 0.125) * 131072)
                rendered = self.call_packed(0x2a6b28, struct.pack('<3I2f2i', OBJECT, INPUT, OUTPUT,
                                                                input_scale, output_scale, channels, frames))
                assert 0 <= rendered * channels <= 131072
            out.extend(struct.pack('<2i', needed, rendered))
            out.extend(self.snapshot())
            out.extend(self.uc.mem_read(OUTPUT, rendered * channels * 4))
            frames_out += rendered
        return bytes(out), frames_out


def signal(pattern, first, frames, channels):
    values = []
    for i in range(first, first + frames):
        for channel in range(channels):
            if pattern == 0:
                value = ((i * 73 + channel * 1009) % 32768 - 16384) / 32768
            elif pattern == 1:
                value = 1.0 if i == 9 + channel else 0.0
            else:
                value = (0.375, -0.25, 0.0, 0.125)[channel % 4]
            values.append(value)
    return struct.pack('<' + 'f' * len(values), *values)


def commands_for(channels, pattern, changing):
    commands = []
    total = 0
    chunks = (0, 1, 7, 31, 255, 512, 13, 97, 0, 511, 64)
    scales = ((1.0, 1.0), (1.0, 0.5), (1.0, 2.0), (1.1, 0.75), (1.0, 0.125), (0.75, 2.0))
    for block, frames in enumerate(chunks):
        scale = scales[block % len(scales)] if changing else scales[pattern % 3]
        commands.append((0, frames, (0, 31, 128, 512)[block % 4], *scale, signal(pattern, total, frames, channels)))
        total += frames
        if block == 6:
            commands.append((1, 0, 512, 1.0, 1.0, b''))
    return commands


def compare(binary, probe, prefix, platform):
    oracle = ResamplerOracle(binary)
    native = NativeProbe(prefix + [str(probe.resolve())], persistent=False, timeout_seconds=30)
    cases = []
    try:
        configs = list(itertools.product((1, 3, 6, 16), (1, 2, 4), range(3), (False, True)))
        configs += [(120, 1, 0, True), (1, 48, 0, True)]
        for index, (quality, channels, pattern, changing) in enumerate(configs):
            commands = commands_for(channels, pattern, changing)
            expected, frames_out = oracle.run(quality, 1024, channels, commands)
            wire = struct.pack('<4i', quality, 1024, channels, len(commands))
            wire += b''.join(struct.pack('<3i2f', *command[:5]) + command[5] for command in commands)
            actual = native.run(wire, len(expected))
            if actual.returncode or actual.stdout != expected:
                offset = next((i for i, (a, b) in enumerate(zip(expected, actual.stdout)) if a != b), None)
                at = max(0, (offset or 0) - 12)
                raise ValueError(f'case {index} quality {quality} channels {channels} pattern {pattern} '
                                 f'changing {changing}: mismatch at {offset}, '
                                 f'{expected[at:at+48].hex()} vs {actual.stdout[at:at+48].hex()} '
                                 f'{len(expected)} vs {len(actual.stdout)} bytes {actual.stderr!r}')
            cases.append({'case': index, 'quality': quality, 'channels': channels, 'pattern': pattern,
                          'live_ratio_changes': changing, 'calls': len(commands), 'output_frames': frames_out,
                          'compared_bytes': len(expected), 'sha256': hashlib.sha256(expected).hexdigest()})
        checked = native.run(struct.pack('<4i', 0, 0, 0, 0), 124)
        assert checked.returncode == 0 and len(checked.stdout) == 124
        assert struct.unpack_from('<i', checked.stdout)[0] == 1
        assert checked.stdout[4:48] == checked.stdout[80:124]
        assert struct.unpack_from('<8i', checked.stdout, 48) == (0, 0, 2, 3, 2, 2, 3, 0)
    finally:
        native.close()
    return {'checkpoint': 'ELA027', 'platform': platform, 'original_i386_sha256': SHA,
            'sequences': len(cases), 'calls': sum(case['calls'] for case in cases),
            'output_frames': sum(case['output_frames'] for case in cases),
            'compared_bytes': sum(case['compared_bytes'] for case in cases),
            'original_functions': ['0x2a7444', '0x29550a', '0x2956bc', '0x2955f0', '0x2a661e', '0x2a669e', '0x2a6b28'],
            'host_bindings': ['C++ allocation and calloc', 'sin', 'ceil and floor'],
            'resampling_pcm_executed_from_original_machine_code': True,
            'native_validation_checks': 8,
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
    print(json.dumps({k: report[k] for k in ('sequences', 'calls', 'output_frames', 'compared_bytes', 'platform')}))
