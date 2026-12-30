#!/usr/bin/env python3
"""Compare the classic streaming wrapper, resampler, core and final drain."""
import argparse
import hashlib
import json
import struct
from pathlib import Path

from compare_original_elastic_spectral import SpectralOracle, STATE_FIELDS
from compare_original_elastic_resampler import SNAPSHOT_FIELDS
from compare_original_elastic_fft import float32
from legacy_image import SHA
from native_probe import NativeProbe
from elastic_stream_fixtures import signal

OUTER, STRETCH = 0x550000, 0x550400
INPUTS, OUTPUTS = 0x570000, 0x570100
SAMPLES, OUTPUT = 0x600000, 0x650000


class StreamOracle(SpectralOracle):
    def __init__(self, binary):
        super().__init__(binary)
        self.import_handlers['_Gestalt'] = self.gestalt

    def gestalt(self):
        selector, destination = self.arguments(2)
        assert selector == 0x70706366  # 'ppcf'; no accelerated CPU features.
        self.put(destination, 0)
        self.finish(0)

    def configure(self, block, channels, rate, quality, stretch, pitch, preserve_stretch=False):
        self.heap = 0x1000000
        self.uc.mem_write(OUTER, bytes(0x300))
        self.put(0x3d9ecc, 0)
        self.call_packed(0x2910a0, struct.pack('<3IfI', OUTER, block, channels, rate, quality))
        assert self.word(0x3d3ea0) == 0x2ad7ea
        self.uc.mem_write(STRETCH, struct.pack('<f', pitch if preserve_stretch else stretch))
        if preserve_stretch:
            assert self.call_packed(0x290906, struct.pack('<IfI', OUTER, stretch, STRETCH)) == 0
        else:
            assert self.call_packed(0x2906f4, struct.pack('<2If', OUTER, STRETCH, pitch)) == 0
        self.channels, self.block = channels, block
        self.put(INPUTS, *(SAMPLES + channel * 0x20000 for channel in range(channels)))
        self.put(OUTPUTS, *(OUTPUT + channel * 0x10000 for channel in range(channels)))
        self.window = self.word(OUTER + 0x1cc)
        return bytes(self.uc.mem_read(STRETCH, 4)) + self.snapshot()

    def snapshot(self):
        offsets = (0x1cc, 0x1bc, 0x1c0, 0x1ac, 0x1b0, 0x1b4, 0x1b8, 0x1d0,
                   0x188, 0x190, 0x194, 0x198)
        data = bytearray(b''.join(self.uc.mem_read(OUTER + offset, 4) for offset in offsets))
        for channel in range(self.channels):
            resampler = self.word(OUTER + 0x1e4 + channel * 4)
            data.extend(b''.join(self.uc.mem_read(resampler + offset, 4) for offset in SNAPSHOT_FIELDS))
            data.extend(self.uc.mem_read(resampler + 0x48, 8))
        available, position = self.word(OUTER + 0x1b0), self.word(OUTER + 0x1b4)
        for channel in range(self.channels):
            data.extend(self.uc.mem_read(self.word(OUTER + 8 + channel * 4), available * 4))
            data.extend(self.uc.mem_read(self.word(OUTER + 0xc8 + channel * 4), max(position, 0) * 4))
        core = self.word(OUTER + 4)
        data.extend(self.uc.mem_read(core + 0x2c, 4))
        for offset, factor, name in STATE_FIELDS:
            count = self.window * factor + int(name in {'phase', 'magnitude', 'synthesis_phase'})
            data.extend(self.uc.mem_read(self.word(core + offset), count * 4))
        for channel in range(self.channels):
            for offset, factor in ((0x658, 1), (0x730, 1), (0x348, 2), (0x4d0, 2), (0x590, 1)):
                data.extend(self.uc.mem_read(self.word(core + offset + channel * 4), self.window * factor * 4))
        return bytes(data)

    def required(self):
        return self.call(0x290622, OUTER)

    def execute(self, action, frames, inputs):
        needed = self.required()
        for channel, data in enumerate(inputs):
            if data: self.uc.mem_write(SAMPLES + channel * 0x20000, data)
            self.uc.mem_write(OUTPUT + channel * 0x10000, struct.pack('<f', 0.125) * self.block)
        result = self.call(0x2906b6, OUTER, OUTPUTS) if action == 2 else self.call(0x2915f2, OUTER, 0 if action == 1 else INPUTS, frames, OUTPUTS)
        pcm = b''.join(self.uc.mem_read(OUTPUT + channel * 0x10000, self.block * 4) for channel in range(self.channels))
        return result, struct.pack('<2i', needed, result) + self.snapshot() + pcm




def cases():
    yield from ((512, 1, 44100.0, 0, 1.0, 1.0, 3), (512, 2, 48000.0, 0, 1.0, 1.0, 3),
                (512, 2, 44100.0, 0, 1.2, 1.0, 2), (512, 2, 48000.0, 0, 0.5, 1.0, 1),
                (512, 2, 44100.0, 0, 1.0, 0.5, 3), (512, 2, 48000.0, 0, 1.0, 2.0, 2),
                (511, 2, 32000.0, 1, 0.73, 1.25, 3), (257, 1, 22050.0, 2, 1.31, 0.75, 2),
                (512, 2, 96000.0, 0, 1.4, 1.0, 1))
    for ratio in (0.1, 1.65, 1.650001, 2.2, 2.200001, 3.2, 3.200001, 4.2, 4.200001, 10.0):
        yield 512, 2, 44100.0, 0, ratio, 1.0, 3
    for pitch in (0.25, 4.0): yield 512, 2, 44100.0, 2, 1.0, pitch, 2
    yield 1, 1, 8000.0, 0, 1.0, 1.0, 0
    yield 4096, 2, 192000.0, 0, 1.2, 1.0, 3


def compare(binary, probe, prefix, platform, limit=None, additional_probes=(), preserve_stretch=False):
    oracle = StreamOracle(binary)
    probes = [(platform, NativeProbe(prefix + [str(probe.resolve())], persistent=False, timeout_seconds=120))]
    probes += [(name, NativeProbe(command, timeout_seconds=120)) for name, command, _ in additional_probes]
    results = []
    for index, (block, channels, rate, quality, stretch, pitch, pattern) in enumerate(cases()):
        if limit and index >= limit: break
        stretch, pitch = float32(stretch), float32(pitch)
        initial = oracle.configure(block, channels, rate, quality, stretch, pitch, preserve_stretch)
        expected = bytearray(initial)
        commands = []
        spans = [(0, len(initial), 'initial')]
        first = 0
        ready = not_ready = partial = 0
        def command(action, frames):
            nonlocal first, ready, not_ready, partial
            inputs = [signal(first, frames, channel, pattern) for channel in range(channels)]
            commands.append(struct.pack('<2i', action, frames) + b''.join(inputs))
            result, data = oracle.execute(action, frames, inputs)
            spans.append((len(expected), len(data), f'command {len(commands)-1}, action {action}, frames {frames}'))
            expected.extend(data)
            first += frames
            ready += action != 2 and result == 0
            not_ready += action != 2 and result == -1
            partial += max(result, 0) if action == 2 else 0
            return result
        for iteration in range(8):
            needed = oracle.required()
            assert 0 <= needed < 32768
            if iteration == 2 and needed > 1:
                command(0, needed // 3)
                needed = oracle.required()
            if iteration == 4: command(0, 0)
            command(0, needed + (7 if iteration == 3 else 0))
        needed = oracle.required()
        if needed > 2: command(0, needed // 3)
        tail_limit = ((oracle.window // 2) // oracle.word(OUTER + 0x1bc) - 1) * oracle.word(OUTER + 0x1c0) + oracle.window // 2
        tail_bound = max(100, (max(0, oracle.word(OUTER + 0x1b4)) + tail_limit) // block +
                         (tail_limit + oracle.word(OUTER + 0x1c0) - 1) // oracle.word(OUTER + 0x1c0) + 10)
        for _ in range(tail_bound):
            result = command(1, 0)
            tail_limit = ((oracle.window // 2) // oracle.word(OUTER + 0x1bc) - 1) * oracle.word(OUTER + 0x1c0) + oracle.window // 2
            if result == -1 and oracle.word(OUTER + 0x1b8) >= tail_limit:
                command(2, 0)
                command(1, 0)
                command(2, 0)
                break
        else: raise ValueError('Tail did not finish')
        wire = struct.pack('<4i3fi', block, channels, quality, int(preserve_stretch), rate, stretch, pitch, len(commands)) + b''.join(commands)
        for probe_platform, native in probes:
            actual = native.run(wire, len(expected))
            if actual.returncode or actual.stdout != expected:
                offset = next((i for i, (a, b) in enumerate(zip(expected, actual.stdout)) if a != b), None)
                where = next((name + f', relative byte {offset-start}' for start, size, name in spans if offset is not None and start <= offset < start+size), 'length')
                at = max(0, (offset or 0) - 12)
                Path('work/ela031').mkdir(parents=True, exist_ok=True)
                Path('work/ela031/mismatch-expected.bin').write_bytes(expected)
                Path('work/ela031/mismatch-actual.bin').write_bytes(actual.stdout)
                Path('work/ela031/mismatch-wire.bin').write_bytes(wire)
                raise ValueError(f'case {index}, {probe_platform}: {where}, offset {offset}: {expected[at:at+48].hex()} vs {actual.stdout[at:at+48].hex()}, bytes {len(expected)}/{len(actual.stdout)}, rc {actual.returncode}, {actual.stderr!r}')
        results.append({'block_frames': block, 'channels': channels, 'sample_rate': rate, 'quality_mode': quality,
                        'stretch': stretch, 'pitch': pitch, 'preserve_stretch': preserve_stretch, 'pattern': pattern, 'input_frames': first,
                        'commands': len(commands), 'command_schedule': [struct.unpack_from('<2i', c) for c in commands], 'ready_blocks': ready, 'not_ready_calls': not_ready,
                        'partial_frames': partial, 'compared_bytes': len(expected), 'sha256': hashlib.sha256(expected).hexdigest()})
        print(f'case {index}, quality {quality}, stretch {stretch}, pitch {pitch}: match, {len(commands)} calls', flush=True)
    for _, native in probes:
        validation = native.run(struct.pack('<4i', 0, 0, 0, 0), 8)
        assert validation.returncode == 0 and struct.unpack('<2i', validation.stdout) == (19, 19), (validation.returncode, validation.stdout, validation.stderr)
        native.close()
    return {'checkpoint': 'ELA031', 'platform': platform, 'original_i386_sha256': SHA,
            'sequences': len(results), 'commands': sum(c['commands'] for c in results),
            'ready_blocks': sum(c['ready_blocks'] for c in results), 'partial_frames': sum(c['partial_frames'] for c in results),
            'compared_bytes': sum(c['compared_bytes'] for c in results), 'native_validation_checks': 19,
            'original_constructor_setter_append_process_output_drain_executed': True,
            'original_resampler_and_all_five_spectral_stages_executed': True,
            'dsp_fixture_supplied': False, 'cpu_feature_binding': 'Gestalt ppcf -> zero; original portable dispatch executes',
            'preserve_stretch': preserve_stretch,
            'scope': 'fixed-ratio classic streaming, mono/stereo, default phase mode and mid/side stereo',
            'host_bindings': ['allocation', 'memset/memcpy/memmove', 'div', 'sin/cos/sinf/cosf/atan2f/floorf/ceilf/ceil', 'Gestalt'],
            'audio_unit_built': False, 'cases': results}


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('original', type=Path); p.add_argument('probe', type=Path)
    p.add_argument('--runner-prefix', action='append', default=[]); p.add_argument('--platform', required=True)
    p.add_argument('--arm64-probe', type=Path); p.add_argument('--qemu', type=Path); p.add_argument('--arm64-output', type=Path)
    p.add_argument('--sanitized-probe', type=Path); p.add_argument('--sanitized-output', type=Path)
    p.add_argument('--limit', type=int); p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    additional = []
    if a.arm64_probe:
        if not a.qemu or not a.arm64_output: p.error('--qemu and --arm64-output required with --arm64-probe')
        additional.append(('aarch64-linux-qemu', [str(a.qemu.resolve()), str(a.arm64_probe.resolve())], a.arm64_output))
    if a.sanitized_probe:
        if not a.sanitized_output: p.error('--sanitized-output required with --sanitized-probe')
        additional.append(('linux-x86_64-asan-ubsan', [str(a.sanitized_probe.resolve())], a.sanitized_output))
    result = compare(a.original, a.probe, a.runner_prefix, a.platform, a.limit, additional)
    for name, _, destination in additional:
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_text(json.dumps(dict(result, platform=name), indent=2) + '\n')
    a.output.parent.mkdir(parents=True, exist_ok=True); a.output.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps({k: result[k] for k in ('sequences', 'commands', 'ready_blocks', 'partial_frames', 'compared_bytes')}))
