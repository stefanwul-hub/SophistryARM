#!/usr/bin/env python3
"""Verify instruction-reachable bounds of four classic-core functions without FDEs."""

import argparse
import hashlib
import json
from pathlib import Path

from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from legacy_image import LegacyImage, SHA

EXPECTED = {0x2a2b6c: 2495, 0x2ac034: 5270, 0x2b9f1e: 2285, 0x2ba80c: 2150}


def verify(binary, expected_bounds=EXPECTED, checkpoint='ELA028'):
    image = LegacyImage(binary.read_bytes())
    decoder = Cs(CS_ARCH_X86, CS_MODE_32)
    functions = []
    for start, expected in expected_bounds.items():
        instructions = {item.address: item for item in decoder.disasm(image.initial[start:start + 0x6000], start)}
        pending, visited = [start], set()
        returns = []
        while pending:
            address = pending.pop()
            while address not in visited:
                instruction = instructions[address]
                visited.add(address)
                if instruction.mnemonic == 'ret':
                    returns.append(hex(address))
                    break
                assert instruction.mnemonic != 'ud2'
                if instruction.mnemonic.startswith('j'):
                    # These bodies have only direct branches and ordinary RETs.
                    # No computed jump or external tail target is accepted.
                    assert instruction.op_str.startswith('0x')
                    target = int(instruction.op_str, 16)
                    assert start <= target < start + expected
                    pending.append(target)
                    if instruction.mnemonic == 'jmp':
                        break
                address += instruction.size
        end = max(address + instructions[address].size for address in visited)
        assert end - start == expected and returns
        functions.append({'address': hex(start), 'bytes': expected, 'reachable_instructions': len(visited),
                          'returns': sorted(returns), 'all_branches_direct_and_inside_body': True,
                          'body_sha256': hashlib.sha256(image.initial[start:end]).hexdigest()})
    return {'checkpoint': checkpoint, 'original_i386_sha256': SHA,
            'method': 'walk reachable direct control flow; calls are not followed', 'functions': functions}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('original', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    report = verify(args.original)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
