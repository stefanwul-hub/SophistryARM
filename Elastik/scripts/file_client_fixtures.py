"""Synthetic, non-musical requests for the original file-client policy."""
import random
import struct


def op(kind, client=0, first=0, count=0, before=0.0, after=0.0):
    return [kind, client, first, count, struct.pack('<d', before).hex(), struct.pack('<d', after).hex()]


def wire(case):
    return struct.pack('<6i', *case['header'], len(case['ops'])) + b''.join(
        struct.pack('<4i', *row[:4]) + bytes.fromhex(row[4]) + bytes.fromhex(row[5]) for row in case['ops'])


def fixtures():
    def case(name, ops, known=127, query=131, present=1, chunk=16, frames=127):
        return dict(name=name, header=[known, query, present, chunk, frames], ops=ops)
    yield case('two-windows-read-only-release-reuse-last-drop', [
        op(1), op(1,1), op(3,0,17,5,999,0.001), op(4,1,-7,42), op(2),
        op(1,2), op(5,2), op(2,1), op(2,2), op(1,0), op(2)])
    yield case('zero-count-leaves-ahead-until-explicit-refresh', [
        op(1), op(3,0,5,17,0,0.001), op(3,0,64,0,0,0.002), op(6),
        op(3,0,3,-11,0,1), op(6), op(5), op(2)])
    for known, query, present in [(127,131,1),(0,131,1),(0,0,1),(0,0,0),(-1,131,1)]:
        for chunk in [1,16,64]:
            ops=[op(1),op(1,1)]
            for first,count in [(-9,3),(-9,9),(-9,10),(-9,999),(0,0),(0,1),(0,-3),
                                (15,1),(16,16),(126,10),(127,0),(127,9),(128,17),
                                (2147483640,100),(-2147483648,2147483647),(1,-2147483648)]:
                ops.append(op(4,0,first,count))
            for first in [-99,0,17,126,127,2147483640]:
                for after in [-1,0,0.00001,0.001,1,float('inf'),float('nan')]:
                    ops += [op(3,1,first,19,-9,after),op(6,1,0,0,99,after)]
            ops += [op(5),op(5,1),op(2),op(2,1)]
            yield case(f'ranges-known{known}-query{query}-reader{present}-chunk{chunk}',ops,known,query,present,chunk,max(known,query,0))
    rng=random.Random(0xe1a040)
    for seed in range(24):
        ops=[];live=[]
        for step in range(90):
            available=[i for i in range(16) if i not in live]
            choice=rng.randrange(9)
            if not live or (choice==0 and available):
                i=rng.choice(available);live.append(i);ops.append(op(1,i))
            elif choice==1:
                i=rng.choice(live);live.remove(i);ops.append(op(2,i))
            elif choice==2:
                ops.append(op(7,rng.randrange(2),rng.choice([0,1,16,127,1025]),rng.choice([0,23,131,1025])))
            else:
                i=rng.choice(live);first=rng.choice([-100,-1,0,15,16,127,128,1000,2147483640])
                count=rng.choice([-9,0,1,16,127,999]);after=rng.choice([0,-1,0.0001,0.001,1,float('inf'),float('nan')])
                ops.append(op(rng.choice([3,4,5,6]),i,first,count,rng.uniform(-2,2),after))
        ops += [op(2,i) for i in live]
        yield case(f'serialized-client-sequence{seed}',ops,chunk=rng.choice([1,7,16,64]),frames=2048)
