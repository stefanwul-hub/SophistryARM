#!/usr/bin/env python3
"""Compare all five default-mode classic-core stages, PCM and spectral state."""

import argparse
import hashlib
import json
import math
import struct
from pathlib import Path

from compare_original_elastic_frames import FramesOracle, OBJECT, SAMPLES, OUTPUT, INPUT_POINTERS, OUTPUT_POINTERS
from compare_original_elastic_fft import float32
from legacy_image import SHA
from native_probe import NativeProbe

STATE_FIELDS = [(0x30, 1, 'assignment'), (0x34, 1, 'peaks'), (0x38, 1, 'scratch'),
                (0x808, 2, 'expected_phase'), (0x654, 1, 'phase'), (0x71c, 1, 'advance'),
                (0x650, 1, 'magnitude'), (0x7f4, 1, 'coefficients'), (0x720, 1, 'rotation'),
                (0x724, 1, 'cosine'), (0x728, 1, 'sine'), (0x72c, 1, 'synthesis_phase'),
                (0x4c8, 2, 'recent_magnitude'), (0x4cc, 2, 'older_magnitude'),
                (0x7fc, 2, 'inverse_energy'), (0x800, 1, 'relative_difference'),
                (0x718, 1, 'reference_input_phase'), (0x7f0, 1, 'reference_output_phase')]


class SpectralOracle(FramesOracle):
    def __init__(self, binary):
        super().__init__(binary)
        self.import_handlers['_cosf'] = self.cosine_float

    def cosine_float(self):
        word, = self.arguments(1)
        value, = struct.unpack('<f', struct.pack('<I', word))
        self.return_float(float32(math.cos(value)))

    def configure(self, window, input_hop, output_hop, channels):
        self.heap = 0x1000000
        self.uc.mem_write(OBJECT, bytes(0x9000))
        percent = float32(100.0 * float32(output_hop / input_hop))
        assert self.call_packed(0x2ac034, struct.pack('<6IfI', OBJECT, window, window, input_hop, output_hop, 2, percent, channels)) == 0
        self.put(INPUT_POINTERS, *([SAMPLES] * channels))
        self.put(OUTPUT_POINTERS, *([OUTPUT] * channels))

    def snapshot(self, window, channels):
        data = bytearray(self.uc.mem_read(OBJECT + 0x2c, 4))
        layout = [(0, 4, 'peak_count')]
        for offset, factor, name in STATE_FIELDS:
            count = window * factor + int(name in {'phase', 'magnitude', 'synthesis_phase'})
            layout.append((len(data), count * 4, name))
            data.extend(self.uc.mem_read(self.word(OBJECT + offset), count * 4))
        for channel in range(channels):
            for offset, factor, name in [(0x658, 1, 'previous_input_phase'), (0x730, 1, 'previous_output_phase'),
                                         (0x348, 2, 'analysis_spectrum'), (0x4d0, 2, 'input_history'), (0x590, 1, 'overlap_history')]:
                layout.append((len(data), window * factor * 4, f'channel{channel}_{name}'))
                data.extend(self.uc.mem_read(self.word(OBJECT + offset + channel * 4), window * factor * 4))
        return bytes(data), layout

    def process(self, window, input_hop, output_hop, channels, inputs):
        output = bytearray()
        for channel, data in enumerate(inputs):
            self.uc.mem_write(SAMPLES, data)
            for stage in range(5):
                self.call(0x2ad7ea, OBJECT, INPUT_POINTERS, OUTPUT_POINTERS, channel * 5 + stage)
            output.extend(self.uc.mem_read(OUTPUT, output_hop * 4))
        state, _ = self.snapshot(window, channels)
        return state + output


def signal(block, channel, first, count, window):
    if block < 2 or block == 11:
        values = [0.0] * count
    elif block < 7:
        values = [0.3 * math.sin((i + channel * 0.125) * 2 * math.pi * 3 / (window * 2)) +
                  0.1 * math.cos((i + channel) * 2 * math.pi * 29 / (window * 2)) for i in range(first, first + count)]
    elif block == 7:
        values = [0.75 if i % 127 == channel else 0.0 for i in range(first, first + count)]
    else:
        values = [((i * 73 + channel * 1009) % 32768 - 16384) / 32768 for i in range(first, first + count)]
    return struct.pack('<' + 'f' * count, *values)


def compare(binary, probe, prefix, platform, max_window):
    oracle = SpectralOracle(binary)
    native = NativeProbe(prefix + [str(probe.resolve())], persistent=False, timeout_seconds=60)
    cases = []
    blocks = 12
    try:
        for window in (16, 64, 256, 1024, 2048, 4096, 8192, 16384, 32768):
            if window > max_window:
                continue
            shapes = ((window // 2, window // 2, 1), (window // 4, window // 2, 2),
                      (window // 4, window // 8, 2), (max(1, window // 32), window // 2, 1))
            for input_hop, output_hop, channels in shapes:
                oracle.configure(window, input_hop, output_hop, channels)
                initial, layout = oracle.snapshot(window, channels)
                expected = bytearray(initial)
                wire = bytearray(struct.pack('<5i', window, input_hop, output_hop, channels, blocks))
                first = 0
                peak_counts = []
                for block in range(blocks):
                    restart = block == 10
                    if restart:
                        oracle.configure(window, input_hop, output_hop, channels)
                        first = 0
                    wire.extend(struct.pack('<i', restart))
                    inputs = [signal(block, channel, first, input_hop, window) for channel in range(channels)]
                    for data in inputs:
                        wire.extend(data)
                    expected.extend(oracle.process(window, input_hop, output_hop, channels, inputs))
                    peak_counts.append(oracle.word(OBJECT + 0x2c))
                    first += input_hop
                actual = native.run(bytes(wire), len(expected))
                if actual.returncode or actual.stdout != expected:
                    offset = next((i for i, (a, b) in enumerate(zip(expected, actual.stdout)) if a != b), None)
                    relative = offset or 0
                    block = -1
                    if relative >= len(initial):
                        block, relative = divmod(relative - len(initial), len(initial) + output_hop * channels * 4)
                    field = next((f'{name}[{(relative-start)//4}]' for start, size, name in layout if start <= relative < start+size), 'PCM')
                    at = max(0, (offset or 0) - 12)
                    raise ValueError(f'window {window}, hops {input_hop}/{output_hop}, channels {channels}, block {block}, {field}: '
                                     f'mismatch at {offset}, {expected[at:at+48].hex()} vs {actual.stdout[at:at+48].hex()}, '
                                     f'{len(expected)} vs {len(actual.stdout)} bytes {actual.stderr!r}')
                cases.append({'window': window, 'input_hop': input_hop, 'output_hop': output_hop, 'channels': channels,
                              'blocks': blocks, 'channel_blocks': blocks * channels, 'peak_counts': peak_counts,
                              'output_pcm_values': blocks * channels * output_hop,
                              'compared_bytes': len(expected), 'sha256': hashlib.sha256(expected).hexdigest()})
                print(f'window {window}, hops {input_hop}/{output_hop}, channels {channels}: match {peak_counts}', flush=True)
    finally:
        native.close()
    return {'checkpoint': 'ELA029', 'platform': platform, 'original_i386_sha256': SHA,
            'sequences': len(cases), 'blocks': sum(case['blocks'] for case in cases),
            'channel_blocks': sum(case['channel_blocks'] for case in cases),
            'output_pcm_values': sum(case['output_pcm_values'] for case in cases),
            'compared_bytes': sum(case['compared_bytes'] for case in cases),
            'all_five_original_classic_core_stages_executed': True,
            'external_synthesis_spectrum_supplied': False,
            'optional_harmonic_mode_tested': False,
            'outer_classic_streaming_processor_ported': False,
            'audio_unit_built': False, 'cases': cases}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('original', type=Path)
    parser.add_argument('probe', type=Path)
    parser.add_argument('--runner-prefix', action='append', default=[])
    parser.add_argument('--platform', required=True)
    parser.add_argument('--max-window', type=int, default=32768)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    report = compare(args.original, args.probe, args.runner_prefix, args.platform, args.max_window)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({k: report[k] for k in ('sequences', 'channel_blocks', 'output_pcm_values', 'compared_bytes', 'platform')}))
