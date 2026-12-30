"""Deterministic cache policy fixtures, with explicit bound file services and GN order."""
import copy
import random
import struct


def string(value):
    raw = value.encode('utf-16-le', 'surrogatepass')
    return struct.pack('<i', len(raw) // 2) + raw


def scalar(value): return float(value)


def file(path, size=1048576, date=0.0, flags=15, step=0):
    return {'path': path, 'bytes': size, 'step': step, 'flags': flags, 'date': date}


def command(op, a=0, b=0, c=0, value=0.0, text=''):
    return {'op': op, 'a': a, 'b': b, 'c': c, 'value': value, 'text': text}


def case(name, commands, files=None, root='/cache', limit=100, used=0.0, now=1000.0, order=0):
    return {'name': name, 'root': root, 'limit': limit, 'used': used, 'now': now, 'order': order,
            'files': files or [file('/cache/A'), file('/cache/B', date=100.0), file('/cache/C', date=200.0)],
            'commands': commands}


def wire(case):
    files = b''.join(string(f['path']) + struct.pack('<3id', f['bytes'], f['step'], f['flags'], scalar(f['date'])) for f in case['files'])
    commands = b''.join(struct.pack('<4id', c['op'], c['a'], c['b'], c['c'], scalar(c['value'])) + string(c['text']) for c in case['commands'])
    return (struct.pack('<i', len(case['commands'])) + string(case['root']) +
            struct.pack('<iddi i', case['limit'], scalar(case['used']), scalar(case['now']), case['order'], len(case['files'])) + files + commands)


def fixtures():
    pub = lambda id: command(0, id)
    lookup = lambda text: command(3, text=text)
    path = lambda text: command(4, text=text)
    rows = [
        case('publish lookup and path', [pub(1), lookup('/A'), lookup('/cache/A'), path('/A'), lookup('/missing')]),
        case('duplicate publication accumulates accounting', [pub(1), pub(1), command(2), lookup('/A')]),
        case('size observed twice', [pub(1), lookup('/A')], [file('/cache/A', size=37, step=1048576)]),
        case('exact quota', [pub(1), pub(2), command(1, 2)]),
        case('oldest first', [pub(3), pub(2), pub(1), command(1, 1)]),
        case('retained oldest survives', [pub(1), pub(2), command(5, 1), command(1, 1), command(6, 1), command(1, 0)]),
        case('multiple uses and absent release', [command(6, 1), command(5, 1), command(5, 1), command(6, 1), pub(1), command(1, 0), command(6, 1), command(2)]),
        case('zero usage object still protects', [pub(1), command(12, 1, 0), command(1, 0), command(6, 1), command(2)]),
        case('counter overflow', [command(12, 1, 2147483647), command(5, 1), command(6, 1), command(6, 1)]),
        case('counter signed wrap at minimum', [command(12, 1, -2147483648), command(6, 1), command(5, 1)]),
        case('delete failure preserves metadata', [pub(1), pub(2), command(1, 0)], [file('/cache/A', flags=13), file('/cache/B')]),
        case('missing file uses stored raw byte count', [pub(1), command(10, 1, 14, 1048576, 0.0), command(1, 0)]),
        case('missing small file subtracts raw bytes', [pub(1), command(10, 1, 14, 31, 0.0), command(1, 0)], [file('/cache/A', size=31)]),
        case('current size used after resize', [pub(1), command(10, 1, 15, 2097152, 0.0), command(1, 0)]),
        case('metadata date remains captured', [pub(1), command(10, 1, 15, 1048576, 999.0), command(1, 0)]),
        case('lookup absent disk file retains metadata', [pub(1), command(10, 1, 14, 1048576), lookup('/A'), path('/A')]),
        case('open failure retains metadata', [pub(1), lookup('/A'), path('/A')], [file('/cache/A', flags=11)]),
        case('absent date protects file', [pub(1), command(1, 0)], [file('/cache/A', flags=7)]),
        case('quota negative and signed sizes', [pub(1), pub(2), command(1, -1)], [file('/cache/A', size=-1), file('/cache/B', size=0)]),
        case('zero-size file', [pub(1), command(1, 0), lookup('/A')], [file('/cache/A', size=0)]),
        case('time advances to eligibility', [pub(1), command(1, 0), command(11, value=1120.0), command(2)], [file('/cache/A', date=1000.0)]),
        case('missing dates sorted after dated entries', [pub(1), pub(2), pub(3), command(1, 0)],
             [file('/cache/A', flags=7), file('/cache/B', date=100.0), file('/cache/C', date=0.0)]),
        case('NaN clock keeps unordered comparison behavior', [pub(1), command(1, 0)], now='nan'),
        case('NaN date keeps unordered comparison behavior', [pub(1), command(1, 0)], [file('/cache/A', date='nan')]),
        case('infinite date protects file', [pub(1), command(1, 0)], [file('/cache/A', date='inf')]),
        case('negative infinite date is eligible', [pub(1), command(1, 0)], [file('/cache/A', date='-inf')]),
        case('NaN accounting skips publication trim but explicit prune sorts', [pub(1), command(2), command(1, 0)], used='nan'),
    ]
    for age in (119.999999999, 120.0, 120.000000001):
        rows.append(case(f'two minute threshold {age}', [pub(1), command(1, 0)], [file('/cache/A', date=1000.0 - age)]))
    for root in ('/cache', '/cache/', '', '/caché', '/音源', '/cacheį'):
        files = [file(root + '/A')]
        queries = (root + '/A', root, root + 'Sibling/A', '/outside/A', 'relative/A', 'įcache/A', '/cachÉ/A', '/音源/A', '')
        commands = [pub(1)]
        for query in queries:
            commands += [command(8, text=query), command(9, text=query), lookup(query)]
        rows.append(case(f'canonical prefixes root {root}', commands, files, root=root))
    for root in ('/cache', '/cache/', '/cacheį', ''):
        for key in ('/A', '//A', '///A', 'relative/A', '', '/', '音源įtake.WAV', '/caféĮabc120.WAV'):
            rows.append(case(f'prepare path {root} {key}', [command(7, 1, 0, text=key), command(7, 0, 1, text=key), command(7, 0, 0, text=key)], root=root))
    for order in range(3):
        rows.append(case(f'equal dates supplied GN order {order}', [pub(3), pub(2), pub(1), command(1, 1)],
                         [file('/cache/A'), file('/cache/B'), file('/cache/C')], order=order))
    rng = random.Random(0xE1A036)
    for index in range(18):
        commands = []
        for _ in range(36):
            op = rng.choices((0, 1, 2, 3, 4, 5, 6, 10, 11), weights=(5, 2, 2, 2, 1, 2, 2, 1, 1))[0]
            id = rng.randrange(1, 4)
            if op == 0: commands.append(pub(id))
            elif op == 1: commands.append(command(1, rng.randrange(-1, 5)))
            elif op == 2: commands.append(command(2))
            elif op in (3, 4): commands.append(command(op, text=rng.choice(('/A', '/cache/B', '/C', '/missing'))))
            elif op in (5, 6): commands.append(command(op, id))
            elif op == 10: commands.append(command(10, id, rng.randrange(16), rng.choice((0, 31, 1048576, 2097152)), rng.choice((0.0, 900.0, 1000.0))))
            else: commands.append(command(11, value=rng.choice((1000.0, 1100.0, 1200.0))))
        rows.append(case(f'seeded sequence {index}', commands, order=index % 3))
    return copy.deepcopy(rows)
