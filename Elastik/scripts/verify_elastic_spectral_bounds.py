#!/usr/bin/env python3
"""Verify classic-core helper bounds and the five-way processing dispatch."""

import argparse
import hashlib
import json
import struct
from pathlib import Path

from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from legacy_image import LegacyImage
from verify_elastic_function_bounds import verify

HELPERS = {0x2a352c: 5128, 0x2a4934: 1538, 0x2a4f36: 334, 0x2a5084: 277, 0x2a519a: 229, 0x2a5280: 136}


def audit(binary):
    report = verify(binary, HELPERS, 'ELA029')
    image = LegacyImage(binary.read_bytes())
    start, size, base = 0x2ad7ea, 7145, 0x2ad7fb
    targets = [(base + offset) & 0xffffffff for offset in struct.unpack_from('<5i', image.initial, base + 0x1cd)]
    assert targets == [0x2adc1a, 0x2add93, 0x2add73, 0x2ad9dc, 0x2adcbf]
    decoder = Cs(CS_ARCH_X86, CS_MODE_32)
    visited, pending = {}, [start] + targets
    while pending:
        address = pending.pop()
        while address not in visited:
            assert start <= address < start + size
            instruction = next(decoder.disasm(image.initial[address:address + 16], address, count=1))
            visited[address] = instruction
            if instruction.mnemonic == 'ret':
                break
            assert instruction.mnemonic != 'ud2'
            if instruction.mnemonic.startswith('j'):
                if address == 0x2ad9c3:
                    assert instruction.mnemonic == 'jmp' and instruction.op_str == 'eax'
                    break
                assert instruction.op_str.startswith('0x')
                pending.append(int(instruction.op_str, 16))
                if instruction.mnemonic == 'jmp':
                    break
            address += instruction.size
    assert max(address + instruction.size for address, instruction in visited.items()) == start + size
    report['processing_dispatch'] = {
        'address': hex(start), 'bytes': size, 'table': hex(base + 0x1cd), 'targets': list(map(hex, targets)),
        'reachable_instructions': len(visited),
        'body_sha256': hashlib.sha256(image.initial[start:start + size]).hexdigest(),
        'sole_computed_jump': '0x2ad9c3; five table entries verified and traversed',
    }
    assembly = '\n'.join(f'{address:08x}  {instruction.bytes.hex()}  {instruction.mnemonic} {instruction.op_str}'
                         for address, instruction in sorted(visited.items())) + '\n'
    return report, assembly


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('original', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--assembly', type=Path, required=True)
    args = parser.parse_args()
    report, assembly = audit(args.original)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + '\n')
    args.assembly.parent.mkdir(parents=True, exist_ok=True)
    args.assembly.write_text(assembly)
    print(json.dumps(report['processing_dispatch']))
