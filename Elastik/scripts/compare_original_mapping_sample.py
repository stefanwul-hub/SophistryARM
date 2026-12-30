#!/usr/bin/env python3
"""Compare original mapping file selection, waiting and ready-handler transitions."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from compare_original_render_cache_key import KeyOracle
from legacy_image import SHA
from mapping_sample_fixtures import fixtures, wire
from native_probe import NativeProbe
from original_keyed_state_oracle import NO_ACTION
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP

CONTEXT, CENTER, CENTER_TABLE = 0x680000, 0x680080, 0x680100
ASSET_TABLE, FILE_TABLE, FILES, ASSETS = 0x680300, 0x680400, 0x682000, 0x690000
SHIM, REGISTER, UNREGISTER, NOTIFY = 0x503c00, 0x503e00, 0x503e10, 0x503e20
FRAMES = [0, 513, 1024, 1, 0]


class MappingOracle(KeyOracle):
    # Earlier model-only oracles bind these two bodies; execute them here.
    def request_sample(self, *unused): pass

    def ignore(self, *args):
        if len(args) < 2 or args[1] != 0x14b252: super().ignore(*args)

    def __init__(self, binary):
        super().__init__(binary)
        hooks = {
            0x14b680: self.fixed_key, 0x79a9c: self.cache_context, 0x7a7d8: self.request,
            0x7a5f0: self.detach, 0x7a4e0: self.lookup, 0x6d8fe: self.notification_center,
            0xfbba4: self.notification_name, 0x14b252: self.replace_file,
            0x1f0b58: self.asset_file, 0x1aca46: self.make_asset, 0x79e7e: self.is_cached,
            0x79ec4: self.zero, 0x79faa: self.zero, 0x1ac7dc: self.zero, 0x1ae634: self.zero,
            0x1ab7c0: self.frame_count, 0x1ab7a0: self.sample_rate,
            0x1f0c06: self.zero, 0x1f0b98: self.zero,
            REGISTER: self.register, UNREGISTER: self.unregister, NOTIFY: self.notify,
        }
        for address, handler in hooks.items():
            self.uc.hook_add(UC_HOOK_CODE, handler, begin=address, end=address)
        self.ready = {}
        self.pending = self.current_key = self.current_source = 0
        self.current_render = False
        self.events = []
        self.client_diagnostics = []
        self.next_asset = ASSETS

    def start(self):
        super().start()
        self.put(self.mapping + 0x8c, 0, 0, -1, -1, 0, 0, 0)
        self.file_tempo = 120.0
        self.uc.mem_write(self.program + 0x10, struct.pack('<d', 120.0))
        self.put(self.mapping + 0x50, 0, 0)
        self.put(CENTER, CENTER_TABLE)
        self.put(CENTER_TABLE + 0x1a4, NOTIFY)
        self.put(CENTER_TABLE + 0x1b4, REGISTER, UNREGISTER)
        for table in (ASSET_TABLE, FILE_TABLE): self.put(table + 0x40, NO_ACTION, NO_ACTION)
        for file in range(1, 5): self.put(FILES + file * 0x100, FILE_TABLE)
        self.keys = [0] + [self.make_string(text) for text in ('/A', '/B', '')]
        self.names = [self.make_string('other'), self.make_string('renderingReady')]
        self.name = self.names[0]

    def key_id(self, key):
        return self.keys.index(key)

    @staticmethod
    def file_id(file):
        if not file: return 0
        assert FILES + 0x100 <= file <= FILES + 0x400 and (file - FILES) % 0x100 == 0
        return (file - FILES) // 0x100

    def active_file(self):
        asset = self.word(self.mapping + 0x8c)
        return self.word(asset + 0xc) if asset else 0

    def fixed_key(self, *unused):
        obj, = self.arguments(1)
        assert obj == self.mapping
        key = self.word(obj + 0x9c)
        if not key and self.current_render and self.current_key:
            key = self.keys[self.current_key]
            self.put(obj + 0x9c, key)
        self.finish(key)

    def cache_context(self, *unused): self.finish(CONTEXT)
    def notification_center(self, *unused): self.finish(CENTER)
    def notification_name(self, *unused): self.finish(self.name)

    def call_waiting_shim(self, values):
        # ABI-only trampoline: let the original setter run inside a cache call.
        # The return address and callee-saved registers belong to the caller.
        code = b'\x55\x89\xe5\x83\xec\x10'
        for value in values:
            code += b'\xc7\x04\x24' + struct.pack('<I', self.mapping)
            code += b'\xc7\x44\x24\x04' + struct.pack('<I', value)
            code += b'\xe8' + struct.pack('<i', 0x14bb38 - (SHIM + len(code) + 5))
        code += b'\x31\xc0\xc9\xc3'
        self.uc.mem_write(SHIM, code)
        # The same shim address is reused by different commands.
        self.uc.ctl_remove_cache(SHIM, SHIM + 128)
        self.uc.reg_write(UC_X86_REG_EIP, SHIM)

    def request(self, *unused):
        context, key, mapping = self.arguments(3)
        assert (context, mapping) == (CONTEXT, self.mapping)
        key = self.key_id(key)
        self.events.append([1, key, 0, 0])
        file = self.ready.get(key, 0)
        if file:
            self.finish(FILES + file * 0x100)
            return
        self.events.append([2, 0, 0, 0])
        previous = self.pending
        self.pending = key
        self.call_waiting_shim([0, 1] if previous else [1])

    def detach(self, *unused):
        context, mapping = self.arguments(2)
        assert (context, mapping) == (CONTEXT, self.mapping)
        self.events.append([2, 0, 0, 0])
        if self.pending:
            self.pending = 0
            self.call_waiting_shim([0])
        else: self.finish()

    def lookup(self, *unused):
        context, key = self.arguments(2)
        assert context == CONTEXT
        key = self.key_id(key)
        file = self.ready.get(key, 0)
        self.events.append([3, key, file, 0])
        self.finish(FILES + file * 0x100 if file else 0)

    def register(self, *unused):
        center, mapping, name, observer = self.arguments(4)
        assert (center, mapping, observer) == (CENTER, self.mapping, self.mapping)
        assert self.string_units(name) == 'renderingReady'
        self.events.append([4, 1, 0, 0]); self.finish()

    def unregister(self, *unused):
        center, mapping, name, observer = self.arguments(4)
        assert (center, mapping, observer) == (CENTER, self.mapping, self.mapping)
        assert self.string_units(name) == 'renderingReady'
        self.events.append([4, 0, 0, 0]); self.finish()

    def notify(self, *unused):
        center, name, mapping = self.arguments(3)
        assert (center, mapping) == (CENTER, self.mapping)
        assert self.string_units(name) == 'KeyMappingHasUpdatedSoundFile'
        self.events.append([6, self.file_id(self.active_file()), 0, 0]); self.finish()

    def source_lookup(self, *unused):
        self.finish(FILES + self.current_source * 0x100 if self.current_source else 0)

    def replace_file(self, *unused):
        mapping, file = self.arguments(2)
        assert mapping == self.mapping
        self.events.append([5, self.file_id(self.active_file()), self.file_id(file), 0])
        # Execute the original replacement and loop-bound calculation body.

    def asset_file(self, *unused):
        asset, = self.arguments(1); self.finish(self.word(asset + 0xc))

    def make_asset(self, *unused):
        file, = self.arguments(1)
        asset = self.next_asset; self.next_asset += 0x20
        assert self.next_asset < 0x6f0000
        self.put(asset, ASSET_TABLE); self.put(asset + 0xc, file); self.finish(asset)

    def is_cached(self, *unused):
        _, file = self.arguments(2); self.finish(int(self.file_id(file) >= 2))

    def frame_count(self, *unused):
        file, = self.arguments(1); self.finish(FRAMES[self.file_id(file)])

    def sample_rate(self, *unused): self.return_float(44100.0)

    def diagnostic(self, *args):
        text, first, last = self.arguments(3)
        if self.bytes_at(text) == b'ETKeyMapping::adjustSoundFileClients failed startSampleIndex:%d stopSampleIndex:%d':
            assert first == last
            self.client_diagnostics.append([first, last]); self.finish()
        else: super().diagnostic(*args)

    def snapshot(self):
        fields = [self.uc.mem_read(self.mapping + 0xa0, 1)[0], self.file_id(self.active_file()),
                  self.word(self.mapping + 0x94), self.word(self.mapping + 0x98),
                  self.key_id(self.word(self.mapping + 0x9c)), self.pending, len(self.events)]
        return struct.pack('<7i', *fields) + b''.join(struct.pack('<4i', *event) for event in self.events)

    def run(self, commands):
        result = self.snapshot()
        for op, a, b, c, start, stop in commands:
            if op == 0:
                self.current_render, self.current_key, self.current_source = bool(a), b, c
                self.put(self.mapping + 0x50, 7 if a else 0, 0)
                self.uc.mem_write(self.mapping + 0x6c, struct.pack('<2f', start, stop))
                self.call(0x14bcd4, self.mapping)
            elif op == 1: self.call(0x14bb38, self.mapping, a)
            elif op == 2:
                self.name = self.names[a]; self.call(0x14bc5c, self.mapping, 0x680050)
            elif op == 3:
                self.ready[a] = b
                if self.pending == a: self.pending = 0
            elif op == 4: self.ready.pop(a, None)
            else: raise ValueError(op)
            result += self.snapshot()
        return result


def compare(binary, probes, limit=None):
    runners = [(name, NativeProbe(command, timeout_seconds=60)) for name, command, _ in probes]
    cases = []
    for index, (name, commands) in enumerate(fixtures()):
        if limit and index >= limit: break
        original = MappingOracle(binary); original.start()
        expected = original.run(commands)
        for platform, native in runners:
            actual = native.run(wire(commands), len(expected))
            if actual.returncode or actual.stdout != expected:
                offset = next((i for i, (x, y) in enumerate(zip(expected, actual.stdout)) if x != y), min(len(expected), len(actual.stdout)))
                raise ValueError(f'{index} {name} {platform}: exit {actual.returncode}, mismatch byte {offset}; '
                                 f'expected {expected[max(0,offset-16):offset+64].hex()}, '
                                 f'got {actual.stdout[max(0,offset-16):offset+64].hex()}, {actual.stderr!r}')
        cases.append({'name': name, 'commands': commands, 'transitions': len(commands),
                      'events': len(original.events), 'compared_bytes': len(expected), 'sha256': hashlib.sha256(expected).hexdigest(),
                      'original_client_range_diagnostics': original.client_diagnostics})
        print(f'mapping sample {index}: {len(commands)} transitions match ({name})', flush=True)
    for _, native in runners:
        result = native.run(struct.pack('<i', 0), 8)
        assert result.returncode == 0 and struct.unpack('<2i', result.stdout) == (12, 1), (result.returncode, result.stdout, result.stderr)
        native.close()
    return {'checkpoint': 'ELA034', 'original_i386_sha256': SHA, 'sequences': len(cases),
            'transitions': sum(case['transitions'] for case in cases), 'events': sum(case['events'] for case in cases),
            'compared_bytes': sum(case['compared_bytes'] for case in cases),
            'original_mapping_update_waiting_and_ready_handler_and_file_replacement_executed': True,
            'original_functions': ['0x14bcd4', '0x14bb38', '0x14bc5c', '0x14b252', '0x14ad4e'],
            'boundaries': ['GN allocation, references and string storage', 'prepared opaque keys, separately verified by ELA033',
                           'source-file lookup and opened-file metadata', 'serialized render request, detach and lookup',
                           'notification center, sample handles and file-cache client operations'],
            'abi_shim_contains_DSP_or_selection_logic': False,
            'native_validation_checks': 12, 'pending_active_job_controller_executed': False,
            'audio_unit_built': False, 'cases': cases}


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('original', type=Path); p.add_argument('probe', type=Path); p.add_argument('--output', type=Path, required=True)
    p.add_argument('--arm64-probe', type=Path); p.add_argument('--qemu', type=Path); p.add_argument('--arm64-output', type=Path)
    p.add_argument('--sanitized-probe', type=Path); p.add_argument('--sanitized-output', type=Path); p.add_argument('--limit', type=int)
    a = p.parse_args(); probes = [('linux-x86_64', [str(a.probe.resolve())], a.output)]
    if a.arm64_probe:
        if not a.qemu or not a.arm64_output: p.error('--qemu and --arm64-output required')
        probes.append(('aarch64-linux-qemu', [str(a.qemu.resolve()), str(a.arm64_probe.resolve())], a.arm64_output))
    if a.sanitized_probe:
        if not a.sanitized_output: p.error('--sanitized-output required')
        probes.append(('linux-x86_64-asan-ubsan', [str(a.sanitized_probe.resolve())], a.sanitized_output))
    report = compare(a.original, probes, a.limit)
    for name, _, destination in probes:
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_text(json.dumps(dict(report, platform=name), indent=2, ensure_ascii=False) + '\n')
    print(json.dumps({k: report[k] for k in ('sequences', 'transitions', 'events', 'compared_bytes')}))
