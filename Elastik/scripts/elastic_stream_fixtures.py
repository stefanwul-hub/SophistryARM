"""Deterministic numeric DSP fixtures, independent of the original emulator."""
import math
import struct


def signal(first, count, channel, pattern):
    if pattern == 0: values = [0.0 if (i + channel) % 2 else -0.0 for i in range(first, first + count)]
    elif pattern == 1: values = [0.75 if i % 997 == channel * 11 else 0.0 for i in range(first, first + count)]
    elif pattern == 2: values = [((i * 73 + channel * 1009) % 32768 - 16384) / 32768 for i in range(first, first + count)]
    else: values = [0.3 * math.sin((i + channel * 0.125) * 0.037) + 0.1 * math.cos((i + channel) * 0.113) for i in range(first, first + count)]
    return struct.pack('<' + 'f' * count, *values)



def wire(case):
    first = 0
    commands = []
    for action, frames in case['command_schedule']:
        commands.append(struct.pack('<2i', action, frames) + b''.join(
            signal(first, frames, channel, case['pattern']) for channel in range(case['channels'])))
        first += frames
    return struct.pack('<4i3fi', case['block_frames'], case['channels'], case['quality_mode'], int(case.get('preserve_stretch', False)),
                       case['sample_rate'], case['stretch'], case['pitch'], len(commands)) + b''.join(commands)
