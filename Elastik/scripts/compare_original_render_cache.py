#!/usr/bin/env python3
"""Compare original cache path/lookup/reference/accounting/pruning policy."""
import argparse
import copy
import hashlib
import json
from pathlib import Path
import struct

from compare_original_render_cache_key import KeyOracle
from legacy_image import SHA
from native_probe import NativeProbe
from original_keyed_state_oracle import NO_ACTION
from render_cache_fixtures import fixtures, scalar, string, wire
from unicorn import UC_HOOK_CODE

CONTEXT, ROOT, PATH_TABLE = 0x680000, 0x680080, 0x680100
DATE_TABLE, NUMBER_TABLE = 0x680400, 0x680500
METADATA, USERS, LOCK, LOCK_TABLE = 0x680600, 0x680700, 0x680800, 0x680900
PATH_NAME, APPEND, IS_DIRECTORY, CREATE_DIRECTORY = 0x503f00, 0x503f10, 0x503f20, 0x503f30
IS_FILE, SIZE, DATE, REMOVE = 0x503f40, 0x503f50, 0x503f60, 0x503f70
PATH_HEAP, FILES, INFO_TABLE = 0x690000, 0x6a0000, 0x3950e8


def signed(value): return value - 0x100000000 if value & 0x80000000 else value

def units(value):
    raw = value.encode('utf-16-le', 'surrogatepass')
    return struct.unpack('<' + 'H' * (len(raw) // 2), raw)


class CacheOracle(KeyOracle):
    def __init__(self, binary, case):
        super().__init__(binary)
        self.case = case
        self.files = copy.deepcopy(case['files'])
        self.clock = scalar(case['now'])
        self.entries = {}
        self.users = {}
        self.events = []
        self.path_names = {}; self.path_objects = {}; self.path_strings = {}; self.next_path = PATH_HEAP
        self.directory_exists = False; self.directory_creation = True; self.directory_failed = False
        self.import_handlers['_strstr'] = self.strstr
        for address, handler in {
            0x66606: self.erase_key, 0x63ade: self.all_values, 0x2d256: self.assign_list,
            0x2b450: self.sort, 0x9af5e: self.system_path, 0x1ab794: self.file_path,
            0x858da: self.integer, 0x85f34: self.int_value, 0x1adefe: self.open_file,
            0x1a808c: self.age, 0x6c39c: self.preferences, 0x6cc88: self.store_limit,
            0xbfd6: self.exception,
            PATH_NAME: self.path_name, APPEND: self.append, IS_DIRECTORY: self.is_directory,
            CREATE_DIRECTORY: self.create_directory, IS_FILE: self.is_file, SIZE: self.size,
            DATE: self.date, REMOVE: self.remove,
        }.items(): self.uc.hook_add(UC_HOOK_CODE, handler, begin=address, end=address)

    def start(self):
        super().start()
        for file in self.files: file['date'] = scalar(file['date'])
        self.put(CONTEXT + 0xc, ROOT, METADATA, LOCK, LOCK, USERS, LOCK)
        self.uc.mem_write(CONTEXT + 0x24, struct.pack('<di', scalar(self.case['used']), self.case['limit']))
        self.put(LOCK, LOCK_TABLE); self.put(LOCK_TABLE + 0x1a4, NO_ACTION); self.put(LOCK_TABLE + 0x1ac, NO_ACTION)
        self.put(PATH_TABLE + 0x40, NO_ACTION, NO_ACTION)
        for slot, function in {0x1bc: PATH_NAME, 0x20c: APPEND, 0x1d0: IS_FILE, 0x1d4: IS_DIRECTORY,
                               0x1d8: SIZE, 0x1e0: DATE, 0x21c: REMOVE, 0x22c: CREATE_DIRECTORY}.items(): self.put(PATH_TABLE + slot, function)
        self.put(DATE_TABLE + 0x40, NO_ACTION, NO_ACTION); self.put(NUMBER_TABLE + 0x40, NO_ACTION, NO_ACTION)
        self.put(INFO_TABLE + 0x48, NO_ACTION)
        self.add_path(self.case['root'], ROOT)
        for index, file in enumerate(self.files, 1):
            self.add_path(file['path']); self.put(FILES + index * 0x100, PATH_TABLE)

    def event(self, type, text='', a=0, b=0, value=0.0): self.events.append((type, text, a, b, value))

    def add_path(self, text, obj=None):
        if obj is None and text in self.path_objects: return self.path_objects[text]
        if obj is None: obj = self.next_path; self.next_path += 0x20; assert self.next_path < 0x69f000
        self.path_names[obj] = text; self.path_objects[text] = obj; self.path_strings[obj] = self.make_string(text)
        self.put(obj, PATH_TABLE); return obj

    def path_name(self, *unused):
        obj, = self.arguments(1); self.finish(self.path_strings[obj])

    def system_path(self, *unused):
        text, = self.arguments(1); self.finish(self.add_path(self.string_units(text)))

    def append(self, *unused):
        obj, part, flag = self.arguments(3); assert flag == 0
        root = self.path_names[obj]; part = self.string_units(part); self.event(1, part)
        path = root + ('' if (root and ord(root[-1]) & 255 == 47) or (part and ord(part[0]) & 255 == 47) else '/') + part
        self.finish(self.add_path(path))

    def is_directory(self, *unused):
        obj, = self.arguments(1); self.event(2, self.path_names[obj], int(self.directory_exists)); self.finish(int(self.directory_exists))

    def create_directory(self, *unused):
        obj, = self.arguments(1); self.event(3, self.path_names[obj], int(self.directory_creation)); self.finish(int(self.directory_creation))

    def file(self, path): return next((f for f in self.files if f['path'] == path), None)

    def is_file(self, *unused):
        obj, = self.arguments(1); path = self.path_names[obj]; file = self.file(path)
        exists = bool(file and file['flags'] & 1); self.event(4, path, int(exists)); self.finish(int(exists))

    def size(self, *unused):
        obj, = self.arguments(1); path = self.path_names[obj]; file = self.file(path); value = file['bytes'] if file else 0
        if file: file['bytes'] = signed((value + file['step']) & 0xffffffff)
        self.event(5, path, value); self.finish(value)

    def date(self, *unused):
        obj, = self.arguments(1); path = self.path_names[obj]; file = self.file(path)
        present = bool(file and file['flags'] & 8); value = file['date'] if present else 0.0
        self.event(6, path, int(present), value=value)
        if not present: self.finish(); return
        obj = self.reserve(0x20); self.put(obj, DATE_TABLE); self.uc.mem_write(obj + 0xc, struct.pack('<d', value)); self.finish(obj)

    def remove(self, *unused):
        obj, = self.arguments(1); path = self.path_names[obj]; file = self.file(path); success = bool(file and file['flags'] & 2)
        if success: file['flags'] &= ~1
        self.event(7, path, int(success)); self.finish(int(success))

    def open_file(self, *unused):
        obj, = self.arguments(1); path = self.path_names[obj]; file = self.file(path)
        id = self.files.index(file) + 1 if file and file['flags'] & 4 else 0
        self.event(8, path, id); self.finish(FILES + id * 0x100 if id else 0)

    def file_path(self, *unused):
        file, = self.arguments(1)
        extra = getattr(self, 'extra_file_path', None)
        if extra and file == extra[0]: self.finish(extra[1]); return
        id = (file - FILES) // 0x100
        assert 1 <= id <= len(self.files); self.finish(self.path_objects[self.files[id - 1]['path']])

    def age(self, *unused):
        obj, = self.arguments(1); value, = struct.unpack('<d', self.uc.mem_read(obj + 0xc, 8))
        self.event(9, value=self.clock); self.return_float(value - self.clock)

    def preferences(self, *unused): self.finish(CONTEXT)

    def store_limit(self, *unused):
        context, number, key = self.arguments(3)
        assert context == CONTEXT and self.string_units(key) == 'renderCacheMaxSize'
        self.event(10, a=self.word(number + 0xc)); self.finish()

    def exception(self, *unused):
        _, fmt = self.arguments(2)
        assert self.cbytes(fmt) == b'ETRenderCacheCtrl::getFilePathWithName() failed on creating directory!'
        self.directory_failed = True; self.finish()

    def strstr(self):
        a, b = self.arguments(2); where = self.cbytes(a).find(self.cbytes(b)); self.finish(0 if where < 0 else a + where)

    def integer_object(self, value):
        obj = self.reserve(0x20); self.put(obj, NUMBER_TABLE); self.put(obj + 0xc, value); return obj

    def integer(self, *unused):
        value, = self.arguments(1); self.finish(self.integer_object(value))

    def int_value(self, *unused):
        obj, = self.arguments(1); self.finish(self.word(obj + 0xc))

    def get_key(self, *args):
        table, key = self.arguments(2)
        if table == METADATA: self.finish(self.entries.get(self.string_units(key), 0))
        elif table == USERS: self.finish(self.users.get(self.string_units(key), 0))
        else: super().get_key(*args)

    def set_key(self, *args):
        table, value, key = self.arguments(3)
        if table == METADATA: self.entries[self.string_units(key)] = value; self.finish()
        elif table == USERS: self.users[self.string_units(key)] = value; self.finish()
        else: super().set_key(*args)

    def erase_key(self, *unused):
        table, key = self.arguments(2)
        if table == METADATA: self.entries.pop(self.string_units(key), None); self.finish()
        elif table == USERS: self.users.pop(self.string_units(key), None); self.finish()

    def ordered(self):
        keys = list(self.entries)
        return sorted(keys, key=units, reverse=bool(self.case['order'])) if self.case['order'] < 2 else keys

    def all_values(self, *unused):
        table, = self.arguments(1)
        if table != METADATA: return
        obj = self.reserve(0x20); self.put(obj, self.vtables['GNList'])
        self.registries[obj] = [self.entries[key] for key in self.ordered()]; self.finish(obj)

    def assign_list(self, *unused):
        obj, source = self.arguments(2); self.registries[obj] = list(self.registries[source]); self.finish()

    def date_value(self, info):
        date = self.word(info + 0x14)
        return None if not date else struct.unpack('<d', self.uc.mem_read(date + 0xc, 8))[0]

    def sort(self, *unused):
        obj, function, context = self.arguments(3); assert (function, context) == (0x1c5936, 0)
        values = self.registries[obj]; self.event(11, a=len(values))
        values.sort(key=lambda info: (self.date_value(info) is None, self.date_value(info) or 0.0)); self.finish()

    def snapshot(self):
        result = bytes(self.uc.mem_read(CONTEXT + 0x24, 8)) + self.f64(0x79dd8, CONTEXT)
        result += struct.pack('<id', self.word(CONTEXT + 0x2c), self.clock)
        keys = self.ordered(); result += struct.pack('<i', len(keys))
        for key in keys:
            info = self.entries[key]; date = self.date_value(info)
            result += string(key) + string(self.string_units(self.word(info + 0xc)))
            result += struct.pack('<iid', self.word(info + 0x10), int(date is not None), date if date is not None else 0.0)
        for file in self.files:
            count = self.users.get(file['path'], 0); result += struct.pack('<2i', int(bool(count)), self.word(count + 0xc) if count else 0)
        for file in self.files: result += struct.pack('<3id', file['bytes'], file['step'], file['flags'], file['date'])
        result += struct.pack('<i', len(self.events))
        for type, text, a, b, value in self.events: result += struct.pack('<i', type) + string(text) + struct.pack('<iid', a, b, value)
        return result

    def run(self):
        result = struct.pack('<i', 0) + self.snapshot()
        for c in self.case['commands']:
            op, a, b, d, value, text = (c[k] for k in ('op', 'a', 'b', 'c', 'value', 'text'))
            if op == 0: self.call(0x7b158, CONTEXT, self.path_objects[self.files[a - 1]['path']]); response = struct.pack('<2i', 1, 1)
            elif op == 1: self.call(0x7a3aa, CONTEXT, a); response = struct.pack('<2i', 1, 1)
            elif op == 2: self.call(0x7a0b4, CONTEXT); response = struct.pack('<2i', 1, 1)
            elif op in (3, 4):
                out = self.call(0x7a4e0 if op == 3 else 0x79d76, CONTEXT, self.make_string(text))
                response = struct.pack('<2i', 1, (out - FILES) // 0x100 if out else 0) if op == 3 else struct.pack('<i', 2) + (string(self.path_names[out]) if out else struct.pack('<i', -1))
            elif op in (5, 6): self.call(0x79ec4 if op == 5 else 0x79faa, CONTEXT, FILES + a * 0x100); response = struct.pack('<2i', 1, 1)
            elif op == 7:
                self.directory_exists, self.directory_creation, self.directory_failed = bool(a), bool(b), False
                out = self.call(0x79ab8, CONTEXT, self.make_string(text))
                response = struct.pack('<i', 2) + (struct.pack('<i', -1) if self.directory_failed else string(self.path_names[out]))
            elif op == 8:
                out = self.call(0x79cf2, CONTEXT, self.make_string(text)); response = struct.pack('<i', 2) + string(self.string_units(out))
            elif op == 9:
                obj = self.add_path(text); token = FILES + 0x2000; self.put(token, PATH_TABLE)
                # is_cached uses only GNSoundFile's path getter.
                self.extra_file_path = (token, obj)
                out = self.call(0x79e7e, CONTEXT, token)
                self.extra_file_path = None
                response = struct.pack('<2i', 1, out)
            elif op == 10:
                f = self.files[a - 1]; f['flags'], f['bytes'], f['date'] = b, d, scalar(value); response = struct.pack('<i', 0)
            elif op == 11: self.clock = scalar(value); response = struct.pack('<i', 0)
            elif op == 12: self.users[self.files[a - 1]['path']] = self.integer_object(b); response = struct.pack('<i', 0)
            else: raise ValueError(op)
            result += response + self.snapshot()
        return result


def compare(binary, probes, limit=None):
    runners = [(name, NativeProbe(command, timeout_seconds=60)) for name, command, _ in probes]; cases = []
    for index, case in enumerate(fixtures()):
        if limit and index >= limit: break
        original = CacheOracle(binary, case); original.start(); expected = original.run()
        for platform, native in runners:
            actual = native.run(wire(case), len(expected))
            if actual.returncode or actual.stdout != expected:
                at = next((i for i, (x, y) in enumerate(zip(expected, actual.stdout)) if x != y), min(len(expected), len(actual.stdout)))
                raise ValueError(f'{index} {case["name"]} {platform}: exit {actual.returncode}, mismatch byte {at}; '
                                 f'expected {expected[max(0,at-16):at+64].hex()}, got {actual.stdout[max(0,at-16):at+64].hex()}, {actual.stderr!r}')
        cases.append(dict(case, transitions=len(case['commands']), events=len(original.events), compared_bytes=len(expected), sha256=hashlib.sha256(expected).hexdigest()))
        print(f'render cache {index}: matches {len(case["commands"])} transitions ({case["name"]})', flush=True)
    for _, native in runners:
        checked = native.run(struct.pack('<i', 0), 8)
        assert checked.returncode == 0 and struct.unpack('<2i', checked.stdout) == (16, 1), (checked.returncode, checked.stdout, checked.stderr)
        native.close()
    return {'checkpoint': 'ELA036', 'original_i386_sha256': SHA, 'sequences': len(cases),
            'transitions': sum(c['transitions'] for c in cases), 'events': sum(c['events'] for c in cases),
            'compared_bytes': sum(c['compared_bytes'] for c in cases),
            'original_cache_policy_and_file_info_factory_executed': True,
            'original_functions': ['0x79ab8', '0x79cf2', '0x79c54', '0x79d76', '0x79dd8', '0x79e7e', '0x79ec4', '0x79faa', '0x7a0b4', '0x7a3aa', '0x7a4e0', '0x7b158', '0x1c5c30'],
            'original_shared_pruning_tail_executed': True,
            'boundaries': ['GN allocation, references, UTF16 strings and dictionary/list/sort semantics',
                           'GN file-path append and native path objects', 'file predicates, size/date, removal and sample opening',
                           'clock and preference storage', 'exception delivery mapped to failed path preparation'],
            'dictionary_iteration_orders_supplied_by_fixture': ['ascending UTF16 key', 'descending UTF16 key', 'insertion order'],
            'sort_binding': 'stable ascending captured date with absent dates last; GN comparator and qsort remain bound',
            'native_validation_checks': 16, 'actual_OS_cache_files_read_written_or_deleted': False, 'audio_unit_built': False, 'cases': cases}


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
        destination.parent.mkdir(parents=True, exist_ok=True); destination.write_text(json.dumps(dict(report, platform=name), indent=2, ensure_ascii=False) + '\n')
    print(json.dumps({k: report[k] for k in ('sequences', 'transitions', 'events', 'compared_bytes')}))
