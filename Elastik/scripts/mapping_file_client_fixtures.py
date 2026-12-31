"""Synthetic mapping replacements and cache-client range requests."""
import random
import struct

def op(kind,a=0,b=0,c=0,x=0.0,y=0.0):
    return [kind,a,b,c,struct.pack('<f',x).hex(),struct.pack('<f',y).hex()]

def wire(case):
    data=struct.pack('<i',len(case['ops']))
    for frames,rate in case['files']:data+=struct.pack('<id',frames,rate)
    for row in case['ops']:data+=struct.pack('<4i',*row[:4])+bytes.fromhex(row[4])+bytes.fromhex(row[5])
    return data

def fixtures():
    files=[[257,44100.5],[1024,48000],[1,1],[65003,96000]]
    def case(name,ops):return dict(name=name,files=files,ops=ops)
    yield case('direct-cached-same-and-null-file-replacements',[
        op(4,0b1010),op(1,1,x=0,y=360),op(1,2,x=300,y=60),op(1,2,x=30,y=180),
        op(1,3,x=0,y=360),op(1,0),op(1,4,x=90,y=90),op(1,0)])
    yield case('waiting-hides-client-and-keeps-pair',[
        op(1,1,x=0,y=360),op(7,1),op(2,240,32),op(7,0),op(1,2,x=0,y=360),op(1,0)])
    yield case('cache-context-absent-preserves-original-reference-only-branch',[
        op(4,15),op(1,1,x=0,y=360),op(3,0),op(1,2,x=0,y=360),op(1,0),op(3,1),op(1,3,x=0,y=360),op(1,0)])
    for flag in [0,1]:
        yield case(f'membership-observed-again-after-release-{flag}',[
            op(4,1 if flag else 0),op(1,1,x=0,y=360),op(5,1,0 if flag else 1),op(1,2,x=0,y=360),op(1,0)])
    for file in range(1,5):
        for start,stop in [(0,360),(360,0),(30,180),(300,60),(90,90),(0.001,0.002),(359.9,359.8)]:
            yield case(f'file{file}-degrees{start}-{stop}',[op(1,file,x=start,y=stop),op(2,19,19),op(2,0,127),op(2,127,0),op(1,0)])
    for rate in [-1,0,0.5,11025.875,384000,float('inf'),float('nan')]:
        yield case('rate-bits-'+struct.pack('<f',rate).hex(),[
            op(6,1,257,x=rate),op(1,1,x=0,y=360),op(2,200,30),op(1,0)])
    rng=random.Random(0xe1a041)
    for seed in range(20):
        operations=[]
        for step in range(80):
            k=rng.randrange(7)
            if k<3:operations.append(op(1,rng.randrange(5),x=rng.choice([0,1,30,90,300,360]),y=rng.choice([0,1,60,90,180,360])))
            elif k==3:operations.append(op(2,rng.choice([0,1,19,128,1000]),rng.choice([0,1,19,128,1000])))
            elif k==4:operations.append(op(3,rng.randrange(2)))
            elif k==5:operations.append(op(4,rng.randrange(16)))
            else:operations.append(op(7,rng.randrange(2)))
        operations += [op(3,1),op(1,0)]
        yield case(f'replacement-sequence{seed}',operations)
