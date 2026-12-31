"""Live mapped-file voice changes, using only numeric PCM fixtures."""
import struct
from mapping_file_client_fixtures import op

def fixtures():
    for direction in [0,1]:
        for start,stop in [(0,360),(90,270),(300,60)]:
            for change in ['same-length','grow','shrink']:
                # With a stale wrapped cursor the original can issue a
                # negative provider count after shortening the file. That
                # unsafe legacy domain is guarded natively, not rendered.
                if start>stop and change=='shrink':continue
                new_frames=257 if change=='same-length' else 513 if change=='grow' else 240 if start>stop else 97
                for attack in [0,1]:
                    yield dict(name=f'file-{direction}-{start}-{stop}-{change}-attack{attack}',loop=[start,stop,direction,1],
                        mix=[0.7,0.65,0],initial=[257,2,11,attack,0,0],ops=[
                            op(1,53),op(2,new_frames,1),op(1,31),op(1,97),op(1,129),op(1,317),op(1,19)])
        yield dict(name=f'waiting-clear-and-resume-{direction}',loop=[0,360,direction,1],mix=[0.875,0.5,0],initial=[384,2,11,0,0,0],ops=[
            op(3,1),op(1,53),op(3,0),op(1,53),op(3,1),op(1,97),op(3,0),op(1,97),
            op(4),op(1,129),op(2,512,2),op(1,129),op(1,317)])
        yield dict(name=f'file-replacement-and-live-degree-edit-{direction}',loop=[10,140,direction,1],mix=[0.7,0.65,0],initial=[384,2,0,0,0,0],ops=[
            op(1,64),op(2,512,3),op(5,x=75,y=280),op(1,64),op(1,200),op(1,127),op(1,521)])
        yield dict(name=f'nonlooping-finish-then-file-replaced-{direction}',loop=[90,270,direction,0],mix=[0.25,0.5,0],initial=[512,2,0,0,0,0],ops=[
            op(1,317),op(2,1024,1),op(1,129),op(1,317)])

def wire(case):
    raw=bytes.fromhex(case['program_state_hex'])
    data=struct.pack('<8i',len(raw),*case['initial'],len(case['ops']))+raw
    return data+b''.join(struct.pack('<4i',*row[:4])+bytes.fromhex(row[4])+bytes.fromhex(row[5]) for row in case['ops'])
