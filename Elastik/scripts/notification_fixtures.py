"""Notification-center commands, including one-shot receiver-side mutations."""
import random
import struct
NAMES=['renderingReady','KeyMappingHasUpdatedSoundFile','other','','音源į','renderingReady','A\0B']
# Fields: operation, center, observer/object, name (-1=null), sender, info, mode, mask, value.
def cmd(op,center=0,observer=1,name=0,sender=0,info=0,mode=1,mask=3,value=0):
    return [op,center,observer,name,sender,info,mode,mask,value]
def observe(observer=1,name=0,sender=0,center=0):return cmd(0,center,observer,name,sender)
def remove(observer=1,name=-1,sender=0,center=0):return cmd(1,center,observer,name,sender)
def post(name=0,sender=5,info=0,mode=1,mask=3,center=0):return cmd(2,center,name=name,sender=sender,info=info,mode=mode,mask=mask)
def fire(center=0):return cmd(3,center)
def distributed(name=0,sender=5,info=0,mode=1,mask=3):return cmd(4,name=name,sender=sender,info=info,mode=mode,mask=mask)
def alive(object,value):return cmd(5,observer=object,value=value)
def case(name,commands,actions=None,main=True,attached=None):
    return dict(name=name,names=NAMES,commands=commands,actions=actions or {},main=main,attached=attached or [True,True,True])
def text(value):
    raw=value.encode('utf-16-le','surrogatepass');return struct.pack('<i',len(raw)//2)+raw
def packed(c):return struct.pack('<9i',*(x if x<0x80000000 else x-0x100000000 for x in c))
def wire(c):
    out=struct.pack('<i',len(c['commands']))+struct.pack('<i',len(c['names']))+b''.join(text(n) for n in c['names'])
    out+=struct.pack('<4i',int(c['main']),*(int(x) for x in c['attached']))
    out+=struct.pack('<i',len(c['actions']))
    for who,actions in c['actions'].items():out+=struct.pack('<2i',int(who),len(actions))+b''.join(packed(x) for x in actions)
    return out+b''.join(packed(x) for x in c['commands'])
def fixtures():
    rows=[case('empty center drops posts',[post(),fire()]),
          case('reverse observer order',[observe(1),observe(2),observe(3),post(info=8),fire()]),
          case('sender filters',[observe(1,sender=5),observe(2,sender=6),observe(3),post(sender=5),fire()]),
          case('duplicate registration retained',[observe(),observe(),post(),fire(),remove(),post(),fire()]),
          case('coalescing keeps latest payload',[observe(),post(info=6),post(info=7),post(info=8),fire()]),
          case('different sender preserves queue order',[observe(),post(sender=5),post(sender=6),post(sender=5,info=8),fire()]),
          case('remove name wildcard ignores sender',[observe(1,0,5),observe(1,1,6),remove(1,-1,5),post(),fire()]),
          case('remove named sender filter',[observe(1,0,5),observe(1,0,6),remove(1,0,5),post(sender=6),fire()]),
          case('unsubscribe after queueing',[observe(),post(),remove(),fire()]),
          case('observer registered after queueing receives',[observe(1,1),post(0),observe(2,0),fire()]),
          case('no observer at post means no pending notification',[post(),observe(),fire()]),
          case('invalid observer is pruned with every registration',[observe(1),observe(2),observe(2,1),alive(2,0),post(),fire()]),
          case('invalid sender skips delivery',[observe(1),observe(2),alive(5,0),post(),fire()]),
          case('null name and null sender diagnostics',[observe(),post(name=-1),post(sender=0),post(name=-1,sender=0),fire()]),
          case('same name in different string objects',[observe(name=0),post(name=5),fire(),remove(name=5)]),
          case('observer lookup reverse and duplicate',[observe(1),observe(2),observe(1),cmd(8,name=0),alive(2,0),cmd(8,name=5),cmd(8,name=-1)]),
          case('self removal during callback',[observe(1),observe(2),post(mode=3),post(mode=3)],{2:[remove(2)]}),
          case('removing earlier observer can repeat current callback',[observe(1),observe(2),observe(3),post(mode=3)],{3:[remove(1)]}),
          case('removing several earlier observers changes reverse index',[observe(1),observe(2),observe(3),post(mode=3)],{3:[remove(1),remove(2)]}),
          case('add during delivery waits until next dispatch',[observe(1),post(mode=3),post(mode=3)],{1:[observe(2)]}),
          case('nested immediate notification',[observe(1),observe(2),post(mode=3)],{2:[post(info=8,mode=3)]}),
          case('callback appends to current drain',[observe(1),post(),fire()],{1:[post(info=8)]}),
          case('callback nested drain changes interleaving',[observe(1),observe(2),post(info=6,mask=0),post(info=7,mask=0),fire()],{2:[fire()]}),
          case('callback invalidates sender',[observe(1),observe(2),post(mode=3)],{2:[alive(5,0)]}),
          case('callback removes all other names',[observe(1),observe(2,1),observe(2,0),post(mode=3)],{2:[remove(2)]}),
          case('distributed fanout deferred on main',[observe(1,center=0),observe(2,center=1),distributed(),fire(0),fire(1),fire(2)]),
          case('distributed worker requests wake',[observe(1),distributed(),fire()],main=False),
          case('distributed worker wakes with no receivers',[distributed()],main=False),
          case('distributed now rejected',[observe(),distributed(mode=3),fire()],main=False),
          case('distributed null center skipped',[observe(1),observe(2,center=1),distributed(),fire(0),fire(1)],attached=[True,False,True]),
          case('distributed callback requeues to all centers',[observe(1),observe(2,center=1),distributed(),fire(0),fire(1)],{1:[distributed(info=7)]},main=False),
          case('repeated distributed target coalesces',[observe(1),distributed(info=6),distributed(info=8),fire()])]
    for mask in [0,1,2,3,4,5,6,7,0xffffffff]:
        rows.append(case(f'coalescing mask {mask:x}',[observe(),post(sender=5,info=6,mask=mask),post(sender=6,info=7,mask=mask),post(sender=5,info=8,mask=mask),post(name=2,mask=mask),fire()]))
    for mode in [0,1,2,3,4,-1]:
        rows.append(case(f'local mode {mode}',[observe(),post(mode=mode),fire()]))
        rows.append(case(f'distributed mode {mode}',[observe(),distributed(mode=mode),fire()],main=False))
    for name in [2,3,4,6]:rows.append(case(f'name {name}',[observe(name=name),post(name=name),fire(),cmd(8,name=name)]))
    rng=random.Random(0xe1a039)
    for index in range(18):
        commands=[]
        for _ in range(40):
            op=rng.choices(range(9),[4,3,5,3,2,1,1,1,1])[0];c=rng.randrange(3);o=rng.randrange(1,5);name=rng.randrange(len(NAMES))
            if op==0:commands.append(observe(o,name,rng.choice([0,5,6]),c))
            elif op==1:commands.append(remove(o,rng.choice([-1,name]),rng.choice([0,5,6]),c))
            elif op==2:commands.append(post(name,rng.choice([5,6]),rng.randrange(9),rng.choice([1,1,3]),rng.randrange(4),c))
            elif op==3:commands.append(fire(c))
            elif op==4:commands.append(distributed(name,rng.choice([5,6]),rng.randrange(9),rng.choice([1,2,3]),rng.randrange(4)))
            elif op==5:commands.append(alive(o,rng.randrange(2)))
            elif op in [6,7]:commands.append(cmd(op,center=c,value=rng.randrange(2)))
            else:commands.append(cmd(8,center=c,name=name))
        commands += [fire(0),fire(1),fire(2)]
        rows.append(case(f'mixed commands {index}',commands))
    return rows
