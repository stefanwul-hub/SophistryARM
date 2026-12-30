"""Synthetic cache-key inputs and binary probe protocol; no emulator required."""
import struct

def config(**values):
    p=dict(path='/Kit/abc120source.WAV',bank='bank-A',separator='.',target_tempo=120.0,file_tempo=120.0,
           algorithm=0,mode=1,semitones=7,cents=0,attached=True,clear=True)
    p.update(values)
    p['target_tempo']=struct.unpack('<f',struct.pack('<f',p['target_tempo']))[0]
    return p


def fixtures():
    paths=('/Kit/abc120source.WAV','abc120source.WAV','/abc120source.WAV','/','',
           '//Dir///abc120.loop.WAV','/Dir/.hidden','/Dir/end.','/Dir/a.','/Dir/..','/a.wav/','x/y',
           '/Boucles/Été.wav','/鼓/loop𝄞.aif','/Dir/abįcd.aif','/Dir/abĮcd.wav','/Dir/abĮcd')
    for path in paths:
        for bank in ('bank-A','','/bank/'):
            yield [config(path=path,bank=bank,target_tempo=120.125)]
    for tempo in (-1.0,-0.0,0.0,0.00001,0.125,0.375,23.125,120.125,120.135,120.145,999.995,1000.0,1000.00006,1300.0):
        for separator in ('.',',','', '٫'):
            yield [config(target_tempo=tempo,separator=separator)]
    for file_tempo in (120.0,120.000001,120.00001):
        for semitones,cents in ((0,0),(0,1),(1,0)):
            yield [config(file_tempo=file_tempo,semitones=semitones,cents=cents)]
    for algorithm,mode in ((-2147483648,2147483647),(1,2),(-1,-1)):
        yield [config(algorithm=algorithm,mode=mode,semitones=-127,cents=-100)]
    yield [config(attached=False)]
    yield [config(),config(target_tempo=130,mode=3,clear=False),config(target_tempo=130,mode=3),
           config(attached=False,clear=False),config(attached=False)]
    yield [config(semitones=0),config(semitones=0,clear=False),config(semitones=1,clear=False),
           config(semitones=0,clear=False),config(semitones=0)]


def wire(sequence):
    data=bytearray(struct.pack('<i',len(sequence)))
    for p in sequence:
        data.extend(struct.pack('<4ifd2i',p['algorithm'],p['mode'],p['semitones'],p['cents'],p['target_tempo'],p['file_tempo'],int(p['attached']),int(p['clear'])))
        for value in (p['path'],p['bank'],p['separator']):
            raw=value.encode('utf-16-le','surrogatepass');data.extend(struct.pack('<i',len(raw)//2));data.extend(raw)
    return bytes(data)


