#!/usr/bin/env python3
"""Execute original render job controller and mapping transitions with bound GN stores."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from compare_original_mapping_sample import MappingOracle, CONTEXT, CENTER, FILES, SHIM
from legacy_image import SHA
from native_probe import NativeProbe
from original_keyed_state_oracle import NO_ACTION
from render_job_fixtures import fixtures, wire
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP

QUEUED, ACTIVE, LOCK, LOCK_TABLE = 0x680600, 0x680700, 0x680800, 0x680900
READY_CENTER, READY_TABLE, READY_NOTIFY = 0x680a00, 0x680b00, 0x503e30
JOB_TABLE = 0x394ee8
FACTORY_SHIM, READY_SHIM = 0x503a00, 0x503b00


class JobsOracle(MappingOracle):
    def __init__(self, binary, order):
        super().__init__(binary)
        self.order = order
        self.tables = {QUEUED: {}, ACTIVE: {}}
        self.job_sources = {}
        for address, handler in {
            0x66606: self.erase_key, 0x63ade: self.all_values, 0x63426: self.all_keys,
            0x2cff4: self.first, 0x2ae60: self.contains,
            0x2aaae: self.remove_list, 0x2d256: self.assign_list,
            0x79cf2: self.canonical, 0x79ab8: self.output_path, 0x1c5456: self.factory,
            0x7a826: self.execute, 0x7b158: self.publish,
            0x6ee22: self.ready_center, READY_NOTIFY: self.post_ready,
        }.items(): self.uc.hook_add(UC_HOOK_CODE, handler, begin=address, end=address)
        image = self.image.mapped()
        for slot in (0x1d0, 0x1e0, 0x1e8, 0x1ec, 0x1f0):
            self.uc.mem_write(JOB_TABLE + slot, bytes(image[JOB_TABLE + slot:JOB_TABLE + slot + 4]))

    def start(self):
        super().start()
        first = self.mapping
        self.mappings = [first]
        for _ in range(2):
            obj = self.reserve(0xb0); self.uc.mem_write(obj, bytes(self.uc.mem_read(first, 0xb0))); self.mappings.append(obj)
        self.configs = {obj: (False, 0, 0) for obj in self.mappings}
        self.paths = {}
        for index, obj in enumerate(self.mappings, 1):
            path = self.make_string(f'/source{index}.WAV'); self.put(obj + 0x24, path); self.paths[path] = obj
        self.put(CONTEXT + 0x40, QUEUED, ACTIVE, LOCK)
        self.put(LOCK, LOCK_TABLE); self.put(LOCK_TABLE + 0x1a4, NO_ACTION); self.put(LOCK_TABLE + 0x1ac, NO_ACTION)
        self.put(READY_CENTER, READY_TABLE); self.put(READY_TABLE + 0x1a4, READY_NOTIFY)
        self.keys_by_text = {self.string_units(key): key for key in self.keys[1:]}

    # These are observed in ELA034; execute the actual queue bodies here.
    def request(self, *unused): pass
    def detach(self, *unused): pass

    def mapping_id(self, mapping): return self.mappings.index(mapping) + 1
    def active_file(self, mapping):
        asset = self.word(mapping + 0x8c)
        return self.word(asset + 0xc) if asset else 0

    def fixed_key(self, *unused):
        obj, = self.arguments(1); render, key_id, _ = self.configs[obj]
        key = self.word(obj + 0x9c)
        if not key and render and key_id: key = self.keys[key_id]; self.put(obj + 0x9c, key)
        self.finish(key)

    def lookup(self, *unused):
        context, key = self.arguments(2); assert context == CONTEXT
        key_id = self.key_id(key); file = self.ready.get(key_id, 0)
        self.events.append([3, 0, key_id, file, 0]); self.finish(FILES + file * 0x100 if file else 0)

    def source_lookup(self, *unused):
        _, _, path = self.arguments(3); file = self.configs[self.paths[path]][2]
        self.finish(FILES + file * 0x100 if file else 0)

    def register(self, *unused):
        center, mapping, name, observer = self.arguments(4)
        assert center == CENTER and mapping == observer and self.string_units(name) == 'renderingReady'
        self.events.append([4, self.mapping_id(mapping), 1, 0, 0]); self.finish()

    def unregister(self, *unused):
        center, mapping, name, observer = self.arguments(4)
        assert center == CENTER and mapping == observer and self.string_units(name) == 'renderingReady'
        self.events.append([4, self.mapping_id(mapping), 0, 0, 0]); self.finish()

    def replace_file(self, *unused):
        mapping, file = self.arguments(2)
        self.events.append([5, self.mapping_id(mapping), self.file_id(self.active_file(mapping)), self.file_id(file), 0])

    def notify(self, *unused):
        center, name, mapping = self.arguments(3)
        assert center == CENTER and self.string_units(name) == 'KeyMappingHasUpdatedSoundFile'
        self.events.append([6, self.mapping_id(mapping), self.file_id(self.active_file(mapping)), 0, 0]); self.finish()

    def ordered(self, table):
        keys = list(self.tables[table])
        return sorted(keys, reverse=bool(self.order)) if self.order < 2 else keys

    def get_key(self, *args):
        table, key = self.arguments(2)
        if table not in getattr(self, 'tables', {}): return super().get_key(*args)
        self.finish(self.tables[table].get(self.string_units(key), 0))

    def set_key(self, *args):
        table, value, key = self.arguments(3)
        if table not in getattr(self, 'tables', {}): return super().set_key(*args)
        self.tables[table][self.string_units(key)] = value; self.finish()

    def erase_key(self, *unused):
        table, key = self.arguments(2)
        if table in self.tables: self.tables[table].pop(self.string_units(key), None); self.finish()

    def make_list(self, values=()):
        obj = self.reserve(0x20); self.put(obj, self.vtables['GNList']); self.registries[obj] = list(values); return obj

    def all_values(self, *unused):
        table, = self.arguments(1)
        if table in self.tables: self.finish(self.make_list(self.tables[table][key] for key in self.ordered(table)))

    def all_keys(self, *unused):
        table, = self.arguments(1)
        if table in self.tables: self.finish(self.make_list(self.keys_by_text[key] for key in self.ordered(table)))

    def first(self, *unused):
        obj, = self.arguments(1); values = self.registries[obj]; self.finish(values[0] if values else 0)

    def contains(self, *unused):
        obj, value = self.arguments(2); self.finish(int(value in self.registries[obj]))

    def remove_list(self, *unused):
        obj, value = self.arguments(2); self.registries[obj].remove(value); self.finish()

    def assign_list(self, *unused):
        obj, source = self.arguments(2); self.registries[obj] = list(self.registries[source]); self.finish()

    def canonical(self, *unused):
        context, key = self.arguments(2); assert context == CONTEXT
        self.events.append([11, 0, self.key_id(key), 0, 0]); self.finish(key)

    def output_path(self, *unused):
        context, key = self.arguments(2); assert context == CONTEXT
        self.events.append([7, 0, self.key_id(key), 0, 0]); self.finish(self.make_string('/cache' + self.string_units(key)))

    def call_shim(self, target, values, result, location):
        # ABI support only; the original observer/notification bodies execute.
        code = b'\x55\x89\xe5\x83\xec\x10'
        for index, value in enumerate(values):
            code += (b'\xc7\x04\x24' if index == 0 else b'\xc7\x44\x24' + bytes([index * 4])) + struct.pack('<I', value)
        code += b'\xe8' + struct.pack('<i', target - (location + len(code) + 5))
        code += b'\xb8' + struct.pack('<I', result) + b'\xc9\xc3'
        self.uc.mem_write(location, code); self.uc.ctl_remove_cache(location, location + 128)
        self.uc.reg_write(UC_X86_REG_EIP, location)

    def factory(self, *unused):
        mapping, path, key = self.arguments(3)
        job = self.reserve(0x34); self.put(job, JOB_TABLE)
        source = self.configs[mapping][2]; self.job_sources[job] = source
        self.put(job + 0x24, key, FILES + source * 0x100 if source else 0, path, self.make_list())
        self.call_shim(0x1c532a, [job, mapping], job, FACTORY_SHIM)

    def execute(self, *unused):
        context, job = self.arguments(2); assert context == CONTEXT
        observers = self.registries[self.word(job + 0x30)]
        self.events.append([8, 0, self.key_id(self.word(job + 0x24)), self.job_sources[job], len(observers)]); self.finish()

    def publish(self, *unused):
        context, path = self.arguments(2); assert context == CONTEXT
        assert path == self.word(self.completing + 0x2c)
        key = self.key_id(self.word(self.completing + 0x24)); self.ready[key] = self.result_id
        self.events.append([9, 0, key, self.result_id, 0]); self.finish()

    def ready_center(self, *unused): self.finish(READY_CENTER)

    def post_ready(self, *unused):
        center, name, mapping = self.arguments(3)
        assert center == READY_CENTER and self.string_units(name) == 'renderingReady'
        self.events.append([10, self.mapping_id(mapping), 0, 0, 0]); self.name = self.names[1]
        self.call_shim(0x14bc5c, [mapping, 0x680050], 0, READY_SHIM)

    def snapshot(self):
        result = b''
        for mapping in self.mappings:
            result += struct.pack('<5i', self.uc.mem_read(mapping + 0xa0, 1)[0], self.file_id(self.active_file(mapping)),
                                  self.word(mapping + 0x94), self.word(mapping + 0x98), self.key_id(self.word(mapping + 0x9c)))
        for table in (QUEUED, ACTIVE):
            keys = self.ordered(table); result += struct.pack('<i', len(keys))
            for key in keys:
                job = self.tables[table][key]; observers = self.registries[self.word(job + 0x30)]
                result += struct.pack('<3i', self.key_id(self.word(job + 0x24)), self.job_sources[job], len(observers))
                result += b''.join(struct.pack('<i', self.mapping_id(obj)) for obj in observers)
        return result + struct.pack('<i', len(self.events)) + b''.join(struct.pack('<5i', *event) for event in self.events)

    def run(self, commands):
        result = self.snapshot()
        for op, a, b, c, d, first, last in commands:
            if op == 0:
                mapping = self.mappings[a - 1]; self.configs[mapping] = (bool(b), c, d)
                self.put(mapping + 0x50, 7 if b else 0, 0); self.uc.mem_write(mapping + 0x6c, struct.pack('<2f', first, last))
                self.call(0x14bcd4, mapping)
            elif op == 1: self.call(0x7a8da, CONTEXT)
            elif op == 2:
                job = self.tables[ACTIVE].get(self.string_units(self.keys[a]), 0)
                if job:
                    self.completing, self.result_id = job, b; self.call(0x7b216, CONTEXT, job)
            elif op == 3: self.ready[a] = b
            elif op == 4: self.ready.pop(a, None)
            elif op == 5: self.call(0x14bb38, self.mappings[a - 1], b)
            elif op == 6:
                self.name = self.names[b]; self.call(0x14bc5c, self.mappings[a - 1], 0x680050)
            else: raise ValueError(op)
            result += self.snapshot()
        return result


def compare(binary, probes, limit=None):
    runners = [(name, NativeProbe(command, timeout_seconds=60)) for name, command, _ in probes]
    cases = []
    for index, case in enumerate(fixtures()):
        if limit and index >= limit: break
        original = JobsOracle(binary, case['order']); original.start(); expected = original.run(case['commands'])
        for platform, native in runners:
            actual = native.run(wire(case), len(expected))
            if actual.returncode or actual.stdout != expected:
                offset = next((i for i, (x, y) in enumerate(zip(expected, actual.stdout)) if x != y), min(len(expected), len(actual.stdout)))
                raise ValueError(f'{index} {case["name"]} order {case["order"]} {platform}: exit {actual.returncode}, mismatch byte {offset}; '
                                 f'expected {expected[max(0,offset-16):offset+64].hex()}, got {actual.stdout[max(0,offset-16):offset+64].hex()}, {actual.stderr!r}')
        cases.append(dict(case, transitions=len(case['commands']), events=len(original.events),
                          compared_bytes=len(expected), sha256=hashlib.sha256(expected).hexdigest()))
        print(f'render jobs {index}: matches {len(case["commands"])} transitions, order {case["order"]} ({case["name"]})', flush=True)
    for _, native in runners:
        checked = native.run(struct.pack('<2i', 0, 0), 8)
        assert checked.returncode == 0 and struct.unpack('<2i', checked.stdout) == (9, 1), (checked.returncode, checked.stdout, checked.stderr)
        native.close()
    return {'checkpoint': 'ELA035', 'original_i386_sha256': SHA, 'sequences': len(cases),
            'transitions': sum(c['transitions'] for c in cases), 'events': sum(c['events'] for c in cases),
            'compared_bytes': sum(c['compared_bytes'] for c in cases),
            'original_controller_and_job_observer_and_mapping_functions_executed': True,
            'original_controller_functions': ['0x7a7d8', '0x7a71a', '0x7a5f0', '0x7a544', '0x7a8da', '0x7b216', '0x1c532a', '0x1c537a'],
            'dictionary_iteration_orders_supplied_by_fixture': ['ascending key', 'descending key', 'insertion order'],
            'original_GN_dictionary_hash_equality_and_iteration_not_executed': True,
            'boundaries': ['GN allocation, references, UTF16 strings and list/dictionary storage',
                           'prepared opaque keys and source file metadata', 'job factory captures first mapping preparation, verified separately by ELA025/ELA032',
                           'cache lookup, canonicalization, output path and result publication',
                           'worker execution callback', 'serialized notification delivery and file-cache client operations'],
            'DSP_executed_in_this_comparison': False, 'native_validation_checks': 9, 'audio_unit_built': False, 'cases': cases}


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
        destination.parent.mkdir(parents=True, exist_ok=True); destination.write_text(json.dumps(dict(report, platform=name), indent=2) + '\n')
    print(json.dumps({k: report[k] for k in ('sequences', 'transitions', 'events', 'compared_bytes')}))
