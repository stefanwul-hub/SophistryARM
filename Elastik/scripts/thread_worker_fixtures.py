"""Synthetic thread-map operations and render-worker stop points."""
import random
import struct
def op(k,a=0,b=0,c=0):return [k,a,b,c]
def wire(case):
    h=case['header'];data=struct.pack('<'+'i'*len(h),*h)
    if h[0]==1:data+=struct.pack('<i',len(case['ops']))+b''.join(struct.pack('<4i',*row) for row in case['ops'])
    return data
def fixtures():
    for tls in [0,1]:
        yield dict(name=f'current-cache-center-and-cleanup-tls{tls}',header=[1,tls],ops=[
            op(1,11),op(1,11),op(1,12),op(6,1),op(6,1),op(6,2),op(4),op(5,0),op(5,1),
            op(3,1),op(5,0),op(2,13),op(7,1),op(1,11),op(7,2),op(15),op(4)])
        yield dict(name=f'managed-entry-and-table-holes-tls{tls}',header=[1,tls],ops=[
            op(11,101),op(11,102),op(8,1,101),op(8,2,102),op(12,1,1),op(12,2,255),
            op(6,1),op(6,2),op(5,0),op(5,1),op(7,1),op(11,103),op(8,3,103),op(5,0),op(5,1),op(15)])
        yield dict(name=f'capacity-and-first-free-slot-tls{tls}',header=[1,tls],ops=[
            op(14,1024,10000),op(2,90000),op(5,1023),op(5,1024),op(5,-1),op(5,-2147483648),
            op(3,512),op(2,90000),op(5,511),op(6,1025),op(15),op(4)])
    yield dict(name='TLS-fast-path-survives-map-removal-original-quirk',header=[1,1],ops=[
        op(1,7),op(3,1),op(1,7),op(10,7),op(1,7),op(7,1),op(7,2)])
    yield dict(name='duplicate-managed-entry-first-match-removal',header=[1,1],ops=[
        op(11,5),op(8,1,5),op(8,1,5),op(4),op(3,1),op(4),op(5,0),op(7,1),op(4)])
    rng=random.Random(0xe1a042)
    for seed in range(20):
        ops=[op(11,100+i) for i in range(8)]
        for i in range(80):
            k=rng.randrange(9)
            if k<2:ops.append(op(1,rng.choice([0,5,11,101,102,1000,2147483646,-2])))
            elif k==2:ops.append(op(2,rng.choice([5,11,101,102,1000])))
            elif k==3:ops.append(op(6,rng.randint(1,8)))
            elif k==4:ops.append(op(rng.choice([3,7]),rng.randint(1,8)))
            elif k==5:ops.append(op(8,rng.randint(1,8),rng.randrange(100,120)))
            elif k==6:ops.append(op(9,rng.randrange(2)))
            elif k==7:ops.append(op(5,rng.choice([-1,0,1,2,7,1000])))
            else:ops.append(op(12,rng.randint(1,8),rng.choice([0,1,127,255])))
        ops.append(op(15));yield dict(name=f'registry-sequence{seed}',header=[1,seed%2],ops=ops)
    for ok,cpus in [(0,99),(1,0),(1,1),(1,2),(1,20),(1,1024),(1,-1)]:
        yield dict(name=f'worker-initial-stop-cpu{ok}-{cpus}',header=[2,1,0,0,ok,cpus])
    for phase in [1,2,3,4,5]:
        for count in ([0] if phase==1 else [1,2,7]):
            yield dict(name=f'worker-stop-phase{phase}-iteration{count}',header=[2,0,phase,count,1,20])
