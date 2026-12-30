"""Metadata-free WAVE writer cases and exact numeric float32 inputs."""
import struct

VALUES = (0,0x80000000,0x3f800000,0xbf800000,0x40000000,0xc0000000,0x3f7ffdf7,0x3f7ffdf8,0x3f7ffdf9,
          0x3f7fffee,0x3f7fffef,0x3f7ffff0,0x3f7dfff8,0x3f7dfff9,0x7f7fffff,0xff7fffff,0x7f800000,0xff800000,
          0x7fc12345,0x7fa12345,0xffc54321,1,0x80000001,0x00800000,0x3eaaaaab)


def pattern(profile, channel, frame, block):
    if profile == 1: return VALUES[(frame + channel * 7 + block * 3) % len(VALUES)]
    if profile == 2:
        value = (frame * 1664525 + channel * 1013904223 + block * 69069) & 0xffffffff
        value ^= value >> 13
        return value * 2246822519 & 0xffffffff
    return struct.unpack('<I', struct.pack('<f', ((frame * 73 + channel * 1009 + block * 137) % 32768 - 16384) / 32768.0))[0]


def case(name, format=0x44, channels=2, rate=44100.0, lengths=(31,17), profile=1, clip=True, open_ok=True, fail=-1, partial=0, maximum=-1):
    return dict(name=name,format=format,channels=channels,rate=rate,lengths=list(lengths),profile=profile,clip=clip,
                open_ok=open_ok,fail=fail,partial=partial,maximum=maximum)


def wire(c):
    return struct.pack('<9id',len(c['lengths']),c['channels'],c['format'],c['profile'],int(c['clip']),int(c['open_ok']),c['fail'],c['partial'],c['maximum'],c['rate']) + struct.pack('<'+'i'*len(c['lengths']),*c['lengths'])


def fixtures():
    rows=[]
    for format in (0x10,0x11,0x12,0x13,0x40,0x41,0x42,0x43,0x44,0x45):
        for channels in (1,2,0x104):
            for clip in (False,True):
                rows.append(case(f'fmt {format:x} channels {channels:x} clip {clip}',format,channels,
                                 lengths=(0,1,7,513),profile=len(rows)%3,clip=clip))
    for rate in (1.9,22050.0,44100.9,48000.0,96000.0,192000.0,384000.0,2147483647.0):
        rows.append(case(f'rate {rate}',rate=rate,profile=0))
    for channels in (0x101,0x102,0x108):rows.append(case(f'channel flag {channels:x}',channels=channels,lengths=(0,129),profile=0))
    rows += [case('empty output',lengths=(0,0)),case('odd 8-bit data without padding',format=0x45,channels=1,lengths=(1,)),
             case('one zero block',lengths=(0,)),case('open failure',open_ok=False)]
    for fail in range(17):
        for partial in (0,1,3):rows.append(case(f'write failure {fail} prefix {partial}',fail=fail,partial=partial))
    for maximum in (0,1,2,3):rows.append(case(f'short writes maximum {maximum}',maximum=maximum))
    return rows
