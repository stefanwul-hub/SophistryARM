#!/usr/bin/env python3
"""Check rejected core inputs preserve state, then compare PCM range endpoints."""

import argparse
import hashlib
import json
import struct
from pathlib import Path

from compare_original_elastic_spectral import SpectralOracle
from native_probe import NativeProbe


def validate(binary, probe, prefix, platform):
    oracle = SpectralOracle(binary)
    oracle.configure(16, 4, 8, 2)
    oracle.process(16, 4, 8, 2, [struct.pack('<4f', *([0.375] * 4))] * 2)
    endpoint = oracle.process(16, 4, 8, 2, [struct.pack('<4f', -32.0, 32.0, 0.0, -0.0),
                                          struct.pack('<4f', 32.0, -32.0, 0.0, -0.0)])
    expected = struct.pack('<3i', 13, 1, 1) + endpoint
    native = NativeProbe(prefix + [str(probe.resolve())], persistent=False, timeout_seconds=30)
    compared = bytearray(expected)
    try:
        actual = native.run(struct.pack('<5i', 0, 0, 0, 0, 0), len(expected))
        assert actual.returncode == 0 and actual.stdout == expected, (actual.returncode, actual.stderr)
        # Exercise the remaining public channel/hop endpoints against complete
        # original core execution, including four channels and ratios 1/32, 32.
        for window, in_hop, out_hop, channels in [(64, 16, 32, 4), (64, 64, 2, 1), (64, 1, 32, 1), (64, 17, 23, 2)]:
            oracle.configure(window, in_hop, out_hop, channels)
            initial, _ = oracle.snapshot(window, channels)
            expected = bytearray(initial)
            wire = bytearray(struct.pack('<5i', window, in_hop, out_hop, channels, 4))
            for block in range(4):
                wire.extend(struct.pack('<i', 0))
                inputs = [struct.pack('<' + 'f' * in_hop,
                                      *[float(((index + block * in_hop + channel) % 17) - 8) * 0.125
                                        for index in range(in_hop)]) for channel in range(channels)]
                for data in inputs:
                    wire.extend(data)
                expected.extend(oracle.process(window, in_hop, out_hop, channels, inputs))
            actual = native.run(bytes(wire), len(expected))
            assert actual.returncode == 0 and actual.stdout == expected, (in_hop, out_hop, channels, actual.stderr)
            compared.extend(expected)
    finally:
        native.close()
    return {'checkpoint': 'ELA029', 'platform': platform, 'rejected_input_checks': 13,
            'rejected_inputs_preserve_spectral_and_frame_state': True,
            'pcm_endpoints_and_signed_zero_match_original': True,
            'additional_endpoint_sequences': 4, 'four_channels_and_hop_ratio_endpoints_match_original': True,
            'unequal_odd_hops_and_nonbinary_ratio_match_original': True,
            'compared_bytes': len(compared), 'sha256': hashlib.sha256(compared).hexdigest()}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('original', type=Path)
    parser.add_argument('probe', type=Path)
    parser.add_argument('--runner-prefix', action='append', default=[])
    parser.add_argument('--platform', required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    report = validate(args.original, args.probe, args.runner_prefix, args.platform)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report))
