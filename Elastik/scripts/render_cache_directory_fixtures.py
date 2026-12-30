"""Finite directory trees and serialized cache-rescan/clear commands."""
import copy
import random
import struct
from render_cache_fixtures import command, string, scalar

# flags: file, remove-file-ok, sound, date, directory, create-ok,
# remove-directory-ok, listed/present.
def node(path, size=37, flags=143, date=0.0, children=(), step=0):
    return dict(path=path,bytes=size,flags=flags,date=date,children=list(children),step=step)

def tree():
    return [node('/cache',flags=240,children=(2,3,7,8,9)),
            node('/cache/A.WAV',size=1048576),node('/cache/sub',flags=240,children=(4,5,6)),
            node('/cache/sub/B.wave',size=513,date=120.0),node('/cache/sub/notes.txt',flags=131),
            node('/cache/sub/bad.wav',flags=139),node('/cache/empty',flags=240),
            node('/cache/missing',flags=128),node('/cache/pinned.wav',size=17),
            node('/other',flags=240,children=(11,12)),node('/other/C.wav',size=8192),node('/other/readme',flags=131)]

def case(name,commands,files=None,root='/cache',default=1,used=99.0,limit=100):
    return dict(name=name,commands=commands,files=copy.deepcopy(files or tree()),root=root,default=default,used=used,limit=limit,now=1000.0,order=0)


def wire(c):
    files=b''
    for f in c['files']:
        files+=string(f['path'])+struct.pack('<3idi',f['bytes'],f['step'],f['flags'],scalar(f['date']),len(f['children']))
        files+=struct.pack('<'+'i'*len(f['children']),*f['children'])
    commands=b''.join(struct.pack('<4id',x['op'],x['a'],x['b'],x['c'],scalar(x['value']))+string(x['text']) for x in c['commands'])
    return struct.pack('<i',len(c['commands']))+string(c['root'])+struct.pack('<iddi',c['limit'],scalar(c['used']),scalar(c['now']),c['default'])+struct.pack('<i',len(c['files']))+files+commands


def fixtures():
    # 0 rebuild, 1 retarget(a==0 selects default), 2 manual clear,
    # 3 publish, 4 retain, 5 release, 6 install usage, 7 mutate node,
    # 8 change clock, 9 lookup path.
    rows=[case('recursive rebuild and lookup',[command(0),command(9,text='/A.WAV'),command(9,text='/sub/B.wave')]),
          case('repeated rebuild does not accumulate accounting',[command(0),command(0),command(0)]),
          case('directory switch then default',[command(0),command(1,10),command(9,text='/C.wav'),command(1,0)]),
          case('same directory is still rescanned and stored',[command(1,1),command(1,1)]),
          case('clear deletes unindexed and non-audio files',[command(0),command(2)]),
          case('presence of zero usage protects',[command(0),command(6,4,0),command(2),command(5,4),command(2)]),
          case('negative usage protects until release',[command(0),command(6,4,-1),command(2),command(5,4),command(2)]),
          case('usage survives rebuild and retarget',[command(4,2),command(0),command(1,10),command(1,1),command(2),command(5,2),command(2)]),
          case('clear before index population',[command(2),command(0)]),
          case('rebuild corrects duplicate publish accounting',[command(3,2),command(3,2),command(0)]),
          case('no quota pruning during rebuild',[command(0),command(1,1)],limit=0),
          case('metadata refresh after external changes',[command(0),command(7,2,143,98304,321.0),command(0)]),
          case('unindexed recognition result changes',[command(0),command(7,6,143,666,21.0),command(0)]),
          case('missing file leaves stale metadata until rebuild',[command(0),command(7,2,128,0),command(9,text='/A.WAV'),command(0)]),
          case('clear does not rescan or refresh surviving metadata',[command(0),command(6,2,0),command(7,2,143,22222,21.0),command(2)]),
          case('manual clear has no age threshold',[command(0),command(2)],files=[node('/cache',flags=240,children=(2,)),node('/cache/new.wav',date=1000.0)]),
          case('manual clear leaves stale absent entries',[command(0),command(7,2,0,0),command(2)]),
          case('root not a directory clear does nothing',[command(0),command(2)],files=[node('/cache',flags=128,children=(2,)),node('/cache/A.wav')]),
          case('default may differ from initial root',[command(1,0)],default=10),
          case('size captured once per scan',[command(0),command(0)],files=[node('/cache',flags=240,children=(2,)),node('/cache/A.wav',step=1048576)])]
    for success in [False,True]:
        fs=tree();fs[9]['flags']=128+(32 if success else 0)
        rows.append(case(f'create directory result ignored {success}',[command(1,10)],files=fs))
        fs=tree();fs[3]['flags'] &= ~2
        if success:fs[3]['flags'] |= 2
        rows.append(case(f'file removal success {success}',[command(0),command(2)],files=fs))
        fs=tree();fs[2]['flags'] &= ~64
        if success:fs[2]['flags'] |= 64
        rows.append(case(f'empty directory removal success {success}',[command(0),command(2)],files=fs))
    for size in [-2147483648,-1,0,2147483647]:
        fs=tree();fs[1]['bytes']=size
        rows.append(case(f'signed file size {size}',[command(0),command(0),command(2)],files=fs))
    for date in ['nan','inf','-inf']:
        fs=tree();fs[1]['date']=date
        rows.append(case(f'date {date}',[command(0),command(2)],files=fs))
    for root in ['/cache/','', '/音源', '/caché', '/cacheį']:
        fs=[node(root,flags=240,children=(2,3,4)),node(root+'/音Į.wav'),node(root+'Sibling/A.wav'),node('/outside/Į.WAV')]
        rows.append(case(f'canonical root {root}',[command(0),command(1,1),command(6,2,0),command(2)],files=fs,root=root))
    fs=tree();fs[0]['children']=[3,9,2,2,7,8];fs[2]['children'].reverse()
    rows.append(case('supplied directory order and duplicate member',[command(0),command(2)],files=fs))
    fs=[node('/cache',flags=240,children=(2,))]
    for depth in range(1,13):fs.append(node('/cache'+'/d'*depth,flags=240,children=(depth+2,)))
    fs.append(node('/cache'+'/d'*12+'/A.wav'))
    rows.append(case('twelve nested directories',[command(0),command(2)],files=fs))
    rng=random.Random(0xe1a038)
    for index in range(18):
        fs=tree();commands=[]
        for _ in range(32):
            op=rng.choice([0,0,1,2,4,5,6,7,9]);id=rng.choice([2,4,5,6,9,11,12])
            if op==1:commands.append(command(1,rng.choice([0,1,10])))
            elif op in [0,2]:commands.append(command(op))
            elif op in [4,5]:commands.append(command(op,id))
            elif op==6:commands.append(command(op,id,rng.choice([-1,0,1,2,2147483647])))
            elif op==7:commands.append(command(op,id,rng.choice([128,131,139,143]),rng.randrange(-7,10000),rng.randrange(-10,1100)))
            else:commands.append(command(op,text=rng.choice(['/A.WAV','/C.wav','/sub/B.wave','/missing'])))
        rows.append(case(f'mixed commands {index}',commands,files=fs))
    return rows
