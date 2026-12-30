"""Serialized multi-mapping queue fixtures with explicit host dictionary order."""
import random
import struct


def update(mapping=1, render=1, key=1, source=1, start=0.0, stop=0.0):
    return [0, mapping, render, key, source, start, stop]


def command(op, a=0, b=0):
    return [op, a, b, 0, 0, 0.0, 0.0]


def wire(case):
    return struct.pack('<2i', len(case['commands']), case['order']) + b''.join(struct.pack('<5i2f', *c) for c in case['commands'])


def fixtures():
    rows = [
        ('empty dispatch', [command(1)]),
        ('shared queued job', [update(), update(2, source=3), command(1), command(2, 1, 2)]),
        ('shared active job', [update(), command(1), update(2, source=3), command(2, 1, 2)]),
        ('remove last queued observer', [update(), update(render=0)]),
        ('remove last active observer', [update(), command(1), update(render=0), command(2, 1, 2), update(2)]),
        ('reattach active without observers', [update(), command(1), update(render=0), update(2, source=3), command(2, 1, 2)]),
        ('replace sole queued job', [update(), update(source=3), command(1), command(2, 1, 2)]),
        ('shared queued job keeps first source', [update(), update(2, source=3), update(source=4), command(1), command(2, 1, 2)]),
        ('three keys dispatch', [update(key=2), update(2, key=1), update(3, key=3), command(1),
                                 command(2, 2, 2), command(2, 3, 3), command(2, 1, 4)]),
        ('retarget shared pending', [update(), update(2), update(key=2, source=3), command(1), command(2, 1, 2), command(2, 2, 3)]),
        ('retarget active', [update(), command(1), update(key=2, source=3), command(2, 1, 2), command(1), command(2, 2, 3)]),
        ('null render key detaches', [update(), update(key=0, source=3), command(1)]),
        ('empty string key', [update(key=3), command(1), command(2, 3, 2)]),
        ('completion without output', [update(), command(1), command(2, 1), update(), command(1), command(2, 1, 2)]),
        ('cache arrives while queued', [update(), command(3, 1, 2), update(), command(1)]),
        ('cache arrives while active', [update(), command(1), command(3, 1, 2), update(), command(2, 1, 3), update()]),
        ('generic ready before completion', [update(), command(6, 1, 1), command(1), command(2, 1, 2), update()]),
        ('eviction and new job', [update(), command(1), command(2, 1, 2), command(4, 1), update(source=3), command(1), command(2, 1, 4)]),
        ('different loop settings share result', [update(start=90, stop=270), update(2, start=270, stop=90),
                                                update(3, start=180, stop=180), command(1), command(2, 1, 2)]),
        ('waiting setter and unrelated signals', [update(), command(5, 1), command(5, 1, 1), command(6, 2, 1),
                                                 command(1), command(2, 1, 2), command(6, 1, 1)]),
    ]
    cases = [{'name': name, 'order': order, 'commands': commands} for name, commands in rows for order in range(3)]
    rng = random.Random(0xE1A035)
    angles = [(0, 0), (360, 360), (90, 270), (270, 90), (180, 180), (0.0001, 359.99997)]
    for index in range(18):
        commands = []
        for _ in range(40):
            op = rng.choices(range(7), weights=(8, 2, 2, 1, 1, 1, 1))[0]
            if op == 0:
                start, stop = rng.choice(angles)
                commands.append(update(rng.randrange(1, 4), rng.randrange(2), rng.randrange(4), rng.randrange(5), start, stop))
            elif op == 1: commands.append(command(1))
            elif op in (2, 3): commands.append(command(op, rng.randrange(1, 4), rng.randrange(5)))
            elif op == 4: commands.append(command(4, rng.randrange(1, 4)))
            else: commands.append(command(op, rng.randrange(1, 4), rng.randrange(2)))
        commands += [command(1), command(2, 1, 2), command(2, 2, 3), command(2, 3, 4)]
        cases.append({'name': f'seeded sequence {index}', 'order': index % 3, 'commands': commands})
    return cases
