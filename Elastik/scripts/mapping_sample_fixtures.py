"""Deterministic mapping selection and ready-notification sequences, no audio."""
import random
import struct


def update(render=0, key=0, source=1, start=0.0, stop=0.0):
    return [0, render, key, source, start, stop]


def command(op, a=0, b=0):
    return [op, a, b, 0, 0.0, 0.0]


def wire(commands):
    return struct.pack('<i', len(commands)) + b''.join(struct.pack('<4i2f', *c) for c in commands)


def fixtures():
    cases = [
        ('ignored notifications', [command(2), command(2, 1)]),
        ('clear preserves indices', [update(start=90, stop=270), update(source=0), command(2, 1)]),
        ('miss complete ready duplicate', [update(1, 1), command(2), command(3, 1, 2), command(2, 1), command(2, 1)]),
        ('unrelated ready before completion', [update(1, 1), command(3, 2, 2), command(2, 1), command(3, 1, 3), command(2, 1)]),
        ('retarget pending', [update(1, 1), update(1, 2, start=270, stop=90), command(3, 1, 2),
                              command(2, 1), command(3, 2, 3), command(2, 1), update(1, 2)]),
        ('direct while pending with old ready key', [update(1, 1), command(3, 1, 2), update(source=1, start=45, stop=315)]),
        ('direct detaches pending', [update(1, 1), update(source=1), command(3, 1, 2), command(2, 1)]),
        ('hit while waiting', [update(1, 1), command(3, 1, 2), update(1, 1, start=90, stop=90)]),
        ('hit detaches other pending', [update(1, 1), command(3, 2, 2), update(1, 2)]),
        ('render without a key', [update(1, 1), update(1, 0, source=3), command(2, 1)]),
        ('empty key is present', [update(1, 3), command(3, 3, 2), command(2, 1)]),
        ('waiting direct without cached key', [update(key=1), command(1, 1), command(1, 1), command(1, 0)]),
        ('waiting setters select a ready file', [command(3, 1, 2), update(1, 1), command(1, 1), command(1, 1), command(1, 0)]),
        ('cached key survives direct selection', [command(3, 1, 2), update(1, 1), update(key=2), command(1, 1), command(2, 1)]),
        ('cached key changes on render update', [command(3, 1, 2), command(3, 2, 3), update(1, 1), update(1, 2)]),
        ('evicted ready file', [command(3, 1, 2), update(1, 1), command(4, 1), update(1, 1), command(2, 1)]),
        ('completion without a file', [update(1, 1), command(3, 1), command(2, 1), update(1, 1)]),
        ('zero and one frame renders', [update(1, 1), command(3, 1, 4), command(2, 1),
                                       command(3, 2, 3), update(1, 2, start=359, stop=359)]),
    ]
    angles = [(0, 0), (360, 360), (0, 360), (360, 0), (90, 270), (270, 90),
              (180, 180), (0.0001, 359.99997), (359.99997, 0.0001), (12.345, 231.123)]
    for file in range(1, 5):
        for start, stop in angles:
            cases.append((f'direct file {file} angles {start} {stop}', [update(source=file, start=start, stop=stop)]))
            cases.append((f'ready file {file} angles {start} {stop}',
                          [command(3, 1, file), update(1, 1, start=start, stop=stop)]))
    rng = random.Random(0xE1A034)
    for index in range(16):
        commands = []
        for _ in range(32):
            op = rng.choices(range(5), weights=(5, 1, 2, 2, 1))[0]
            if op == 0:
                start, stop = rng.choice(angles)
                commands.append(update(rng.randrange(2), rng.randrange(4), rng.randrange(5), start, stop))
            elif op == 1: commands.append(command(1, rng.randrange(2)))
            elif op == 2: commands.append(command(2, rng.randrange(2)))
            elif op == 3: commands.append(command(3, rng.randrange(1, 4), rng.randrange(5)))
            else: commands.append(command(4, rng.randrange(1, 4)))
        cases.append((f'seeded sequence {index}', commands))
    return cases
