#!/usr/bin/env python3
"""Compare the original offline worker and PCM tail fade with a bound processor."""

import argparse
import hashlib
import itertools
import json
import struct
from pathlib import Path

from compare_original_program_sample_transform import (
    ASSET, FILE, LOCK, LOCK_VTABLE, PROCESSOR, TransformOracle, fixture,
)
from compare_original_program_voice import VOICE
from compare_original_program_voice_render import DATA, OUTPUTS, STRIDE
from legacy_image import SHA
from native_probe import NativeProbe
from original_keyed_state_oracle import NO_ACTION
from unicorn import UC_HOOK_CODE

MOCK, MOCK_TABLE, WRITER = 0x53a000, 0x53b000, 0x53c000
NEEDED, PROCESS, RATIOS, DRAIN = 0x503800, 0x503820, 0x503840, 0x503860
INPUTS = (0x710000, 0x730000)
OUTPUT_BUFFERS = (0x760800, 0x762800)
INSTRUMENT = 0x534000


def pcm(channel, first, count):
    return [((i * 73 + channel * 1009) % 32768 - 16384) / 32768 for i in range(first, first + count)]


def generated(seed, signature):
    return [[((i * 73 + channel * 1009 + seed * 137 + (signature & 0xffff)) % 32768 - 16384) / 32768
             for i in range(512)] for channel in range(2)]


class RenderOracle(TransformOracle):
    def __init__(self, binary):
        super().__init__(binary)
        self.uc.mem_write(0xa8fe, b'\xd9\xee\xc3')
        for addr, handler in {
            NEEDED: self.needed, PROCESS: self.process, RATIOS: self.ratios, DRAIN: self.drain,
            0x1afed2: self.read_source, 0x1ae48c: self.create_writer,
            0x1ad60a: self.append, 0x1ac7dc: self.close_writer,
            0x79a9c: self.get_cache, 0x7b216: self.completed, 0x67f76: self.get_lock,
            0x1f0c92: self.read_rendered, 0x1f0c06: self.identity, 0x1f0b98: self.identity,
            0x15f8e4: self.zero, 0x1b35a: self.zero, 0x1b3bc: self.one,
        }.items():
            self.uc.hook_add(UC_HOOK_CODE, handler, begin=addr, end=addr)
        self.put(MOCK, MOCK_TABLE)
        for offset, function in ((8, PROCESS), (0x10, NEEDED), (0x18, RATIOS), (0x20, DRAIN)):
            self.put(MOCK_TABLE + offset, function)

    def zero(self, *unused):
        self.finish()

    def one(self, *unused):
        self.finish(1)

    def get_lock(self, *unused):
        self.finish(LOCK)

    def observe_processor(self, *unused):
        super().observe_processor()
        self.put(PROCESSOR + 0x80, MOCK, *INPUTS, *OUTPUT_BUFFERS)
        self.put(FILE + 0x14, self.channels)
        self.put(FILE + 0x20, 0x44)
        self.put(FILE + 0x24, self.source_frames)
        for addr in OUTPUT_BUFFERS:
            # Include prefix space for the original negative tail index.
            self.uc.mem_write(addr - 512, bytes(512 * 4 + 512))

    def ratios(self, *unused):
        processor, stretch, pitch_pointer = self.arguments(3)
        assert processor == MOCK
        self.trace.extend((1, stretch, self.word(pitch_pointer) & 0xffffffff, 0))
        self.finish()

    def needed(self, *unused):
        processor, = self.arguments(1)
        assert processor == MOCK
        requests = [64, 513, 0, 22520, 225, 0, 19, 512]
        count = requests[self.profile]
        if self.profile == 2:
            count = [0, 7, 0, 0, 1024, 0, 3, 0][self.calls % 8]
        if self.profile == 5:
            count = [0, 0, 37, 0, 0, 97][self.calls % 6]
        self.trace.extend((2, count, 0, 0))
        self.finish(count)

    def fill(self, outputs, values):
        assert len(outputs) == len(values)
        for address, samples in zip(outputs, values):
            if samples:
                self.uc.mem_write(address, struct.pack('<' + 'f' * len(samples), *samples))

    def process(self, *unused):
        processor, inputs, frames, outputs = self.arguments(4)
        assert processor == MOCK and frames <= 22520
        signature = 2166136261
        if inputs:
            buffers = [self.word(inputs + channel * 4) for channel in range(2)]
            assert tuple(buffers) == INPUTS
            for address in buffers:
                for word, in struct.iter_unpack('<I', self.uc.mem_read(address, frames * 4)):
                    signature = ((signature ^ word) * 16777619) & 0xffffffff
        self.trace.extend((3, int(bool(inputs)), frames, signature))
        self.calls += 1
        assert tuple(self.word(outputs + channel * 4) for channel in range(2)) == OUTPUT_BUFFERS
        self.fill(OUTPUT_BUFFERS, generated(self.calls, signature))
        code = 0
        if not inputs:
            code = -1 if self.flushed >= self.flush_blocks else 0
            self.flushed += 1
        self.finish(code)

    def drain(self, *unused):
        processor, outputs = self.arguments(2)
        assert processor == MOCK and tuple(self.word(outputs + c * 4) for c in range(2)) == OUTPUT_BUFFERS
        self.trace.extend((4, self.tail, 0, 0))
        self.fill(OUTPUT_BUFFERS, generated(self.calls + 100, 0))
        self.finish(self.tail)

    def read_source(self, *unused):
        source, outputs, first, count = self.arguments(4)
        assert source == FILE and first + count <= self.source_frames
        addresses = [self.word(outputs + c * 4) for c in range(self.channels)]
        assert addresses == list(INPUTS[:self.channels])
        self.trace.extend((5, first, count, 0))
        self.fill(addresses, [pcm(c, first, count) for c in range(self.channels)])
        self.finish()

    def create_writer(self, *unused):
        _, _, channels, rate_low, rate_high, format_ = self.arguments(6)
        assert channels == self.channels and format_ == 0x44
        self.uc.mem_write(WRITER, bytes(0x80))
        self.put(WRITER, self.word(FILE))
        self.put(WRITER + 0x14, channels)
        self.put(WRITER + 0x18, rate_low, rate_high)
        self.finish(WRITER)

    def append(self, *unused):
        writer, outputs, frames = self.arguments(3)
        assert writer == WRITER and frames <= 512
        for channel in range(self.channels):
            samples = self.uc.mem_read(self.word(outputs + channel * 4), frames * 4)
            self.audio[channel].extend(samples)
        self.put(WRITER + 0x24, self.word(WRITER + 0x24) + frames)
        self.write_sizes.append(frames)
        self.finish()

    def close_writer(self, *unused):
        writer, = self.arguments(1)
        assert writer == WRITER
        self.closed = True
        self.finish()

    def get_cache(self, *unused):
        self.finish(0)

    def completed(self, *unused):
        _, job = self.arguments(2)
        assert job == self.word(PROCESSOR + 0x98) and self.closed
        self.notified = True
        self.finish()

    def read_rendered(self, *unused):
        asset, dest, channel, first, frames, *unused = self.arguments(9)
        assert asset == ASSET and channel < 2
        raw = self.audio[channel][first * 4:(first + frames) * 4]
        assert len(raw) == frames * 4
        if raw:
            self.uc.mem_write(dest, bytes(raw))
        self.finish(1)

    def playback(self):
        program = self.source_args[0]
        mapping = self.call(0x15f296, program, 36)
        for offset, value in ((0x2c, 0x3f800000), (0x64, 0x3f000000), (0x6c, 0), (0x70, 0x43b40000),
                              (0x58, 1), (0x5c, 0), (0x30, 0), (0x34, 0)):
            self.put(mapping + offset, value)
        self.put(mapping + 0x8c, ASSET, ASSET, -1, -1)
        self.put(ASSET + 0xc, WRITER)
        self.put(WRITER + 0x54, FILE)
        self.call(0x14af3e, mapping)
        self.uc.mem_write(VOICE, bytes(0x130))
        self.put(INSTRUMENT, 0x36d648)
        self.put(INSTRUMENT + 0xbc, program)
        self.put(VOICE, 0x38b288)
        self.put(VOICE + 0x80, INSTRUMENT)
        self.put(VOICE + 0x58, 2)
        self.call(0x152e74, VOICE, 36, 95, 0)
        self.put(OUTPUTS, DATA + 16, DATA + STRIDE + 16)
        out = bytearray()
        for frames in (31, 97, 129):
            for channel in range(2):
                self.fill([DATA + channel * STRIDE], [[0.125] * (frames + 8)])
            self.call(0x1532f8, VOICE, 0, OUTPUTS, frames)
            assert self.uc.mem_read(VOICE + 0x92, 1) == b'\1'
            out.extend(struct.pack('<Bi', 0, self.word(VOICE + 0xb4)))
            for channel in range(2):
                out.extend(self.uc.mem_read(DATA + channel * STRIDE, (frames + 8) * 4))
        return bytes(out)

    def render(self, raw, frames, channels, profile, flush_blocks, tail):
        self.source_frames, self.channels, self.profile = frames, channels, profile
        self.flush_blocks, self.tail = flush_blocks, tail
        self.calls = self.flushed = 0
        self.trace, self.write_sizes = [], []
        self.closed = self.notified = False
        self.audio = [bytearray(), bytearray()]
        plan = super().run(raw, 44100, frames)
        assert self.closed and self.notified
        wanted = struct.unpack_from('<i', plan, len(plan) - 4)[0]
        count = len(self.audio[0]) // 4
        if channels == 1:
            self.audio[1].extend(bytes(count * 4))
        gain = bytes(self.uc.mem_read(PROCESSOR + 0x94, 4))
        out = struct.pack('<Bii', 0, wanted, count) + gain + struct.pack('<I', len(self.trace))
        out += struct.pack('<' + 'I' * len(self.trace), *self.trace)
        out += self.audio[0] + self.audio[1]
        if count > 1 and channels == 2:
            out += self.playback()
        return out, count


def compare(original_binary, probe, prefix, platform):
    original = RenderOracle(original_binary)
    native = NativeProbe(prefix + [str(probe.resolve())], persistent=True)
    cases = []
    try:
        controls = [(0, 0, 1.0), (7, -2, 0.5), (-5, 3, 2.0), (12, -100, 0.75)]
        configs = list(itertools.product((31, 100, 513, 1731), range(8), controls))
        configs += [(1, 3, (0, 0, 1.0)), (0, 7, (0, 0, 1.0))]
        for index, (frames, profile, (semitones, cents, factor)) in enumerate(configs):
            channels = 1 if index % 11 == 0 else 2
            flush_blocks, tail = index % 3, (0, 1, 31, 127, 512)[index % 5]
            model = fixture('/Kit/abc120source.WAV', '120', index % 3, semitones, cents, index % 5, factor)
            raw = original.write_archive(model.objects)
            expected, count = original.render(raw, frames, channels, profile, flush_blocks, tail)
            wire = struct.pack('<6i', len(raw), frames, channels, profile, flush_blocks, tail) + raw
            actual = native.run(wire, len(expected))
            if actual.returncode or actual.stdout != expected:
                offset = next((i for i, (a, b) in enumerate(zip(expected, actual.stdout)) if a != b), None)
                raise ValueError(f'case {index}: frames {frames} channels {channels} profile {profile}, '
                                 f'byte {offset}, expected {expected[:81].hex()} vs {actual.stdout[:81].hex()}, '
                                 f'{len(expected)} vs {len(actual.stdout)} bytes {actual.stderr!r}')
            cases.append({'case': index, 'source_frames': frames, 'channels': channels, 'profile': profile,
                          'result_frames': count, 'write_blocks': len(original.write_sizes),
                          'trace_events': len(original.trace) // 4,
                          'sha256': hashlib.sha256(expected).hexdigest()})
        native_checks = []
        for profile, status in ((8, 4), (9, 5), (10, 6), (11, 4), (12, 4), (13, 5), (14, 3), (15, 3), (16, 4)):
            model = fixture('/Kit/abc120source.WAV', '120', 1, 7, 0, 1, 0.125)
            raw = original.write_archive(model.objects)
            wire = struct.pack('<6i', len(raw), 513, 2, profile, 0, 31) + raw
            # Failure returns a status, empty sample metadata, and its trace.
            actual = native.run(wire, 17)
            assert actual.returncode == 0
            code, wanted, count, gain, words = struct.unpack('<BiifI', actual.stdout)
            rest = native.run(b'', words * 4)
            assert rest.returncode == 0 and code == status and (wanted, count, gain) == (0, 0, 0.0)
            native_checks.append({'profile': profile, 'status': code})
    finally:
        native.close()
    return {'checkpoint': 'ELA026', 'platform': platform, 'original_i386_sha256': SHA,
            'sequences': len(cases), 'rendered_frames': sum(case['result_frames'] for case in cases),
            'write_blocks': sum(case['write_blocks'] for case in cases),
            'voice_playback_sequences': sum(case['result_frames'] > 1 and case['channels'] == 2 for case in cases),
            'original_functions': ['0x1c4930', '0x1c47a8', '0x1532f8', '0x152e74', '0x152664'],
            'host_bindings': ['GN objects', 'source PCM and rendered-file writer', 'offline processor callbacks',
                              'file locks and cache completion notification'],
            'elastic_processor_replaced_by_deterministic_fixture': True,
            'elastic_dsp_ported': False, 'audio_unit_built': False,
            'native_failure_checks': native_checks, 'cases': cases}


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
    print(json.dumps({k: report[k] for k in ('sequences', 'rendered_frames', 'write_blocks', 'voice_playback_sequences', 'platform')}))
