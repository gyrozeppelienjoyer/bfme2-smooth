# act.py FILM : the scripts of a film, as plain instructions
import sys,os,struct; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from apt2 import *
f=Film(sys.argv[1]); d=f.d; C=[]
for i in range(struct.unpack_from('<I',f.c,24)[0]):
    t,v=struct.unpack_from('<II',f.c,32+8*i); C.append(f.c[v:f.c.index(b'\0',v)].decode('latin1') if t==1 else ('fn',t,v))
N={0x0A:'add',0x0B:'sub',0x0C:'mul',0x0D:'div',0x12:'not',0x17:'pop',0x1C:'getvar',0x1D:'setvar',0x21:'concat',0x22:'getprop',0x23:'setprop',0x26:'trace',0x3C:'deflocal',0x3D:'call',0x3E:'return',0x40:'new',0x47:'add',0x48:'less',0x49:'equal',0x4E:'getmember',0x4F:'setmember',0x50:'inc',0x52:'callmethod',0x06:'play',0x07:'stop',0x96:'push',0x99:'jump',0x9D:'if',0x8E:'function2',0x9B:'function',0x88:'pool',0x87:'storereg',0x4C:'dup',0x67:'greater',0x9F:'gotoframe2',0x8B:'settarget',0x8C:'gotolabel',0x81:'gotoframe',
 0x59:'EA_ZERO_PUSH?',0x56:'pushThis',0x57:'pushGlobal',0x58:'pushZero',0x59:'pushTrue?',0x5A:'5A',0x5B:'callFuncPop?',0x5C:'callFunc?',0x5D:'callMethodPop?',0x5E:'5E',0x5F:'5F',0x70:'pushZeroVar?',0x71:'71',0x72:'72',0x73:'73',0x74:'74',0x75:'75',0x76:'76',0x77:'pushUndef?'}
def u(o): return struct.unpack_from('<I',d,o)[0]
def al(o): return (o+3)&~3
def const(i,pool): 
    try: return repr(C[pool[i]]) if pool else '#%d'%i
    except Exception: return '#%d'%i
def run(o,pool,ind,limit=900):
    n=0
    while n<limit:
        n+=1; a=o; op=d[o]; o+=1; s=''
        if op==0: print('%s%05X end'%(ind,a)); return
        if op==0x88:
            o=al(o); k,p=u(o),u(o+4); o+=8; pool=[u(p+4*i) for i in range(k)]; s=' '.join(str(C[x]) if x<len(C) else '?%d'%x for x in pool)[:200]
        elif op in (0x99,0x9D,0xB8): o=al(o); s='-> %05X'%((o+4+struct.unpack_from('<i',d,o)[0])&0xFFFFFF); o+=4
        elif op==0x8E:
            o=al(o); nm,na,_,pa,sz=u(o),u(o+4),u(o+8),u(o+12),u(o+16); args=[f.z(u(pa+8*i+4)) for i in range(min(na,12))] if pa<len(d) else []; o+=28; print('%s%05X function2 %s(%s)'%(ind,a,f.z(nm),', '.join(args))); run2(o,o+sz,pool,ind+'    '); o+=sz; continue
        elif op==0x9B:
            o=al(o); nm,na,pa,sz=u(o),u(o+4),u(o+8),u(o+12); args=[f.z(u(pa+4*i)) for i in range(min(na,12))]; o+=24; print('%s%05X function %s(%s)'%(ind,a,f.z(nm),', '.join(args))); run2(o,o+sz,pool,ind+'    '); o+=sz; continue
        elif op==0x96:
            o=al(o); k,p=u(o),u(o+4); o+=8; R=[]
            for i in range(k):
                v=C[u(p+4*i)] if p and u(p+4*i)<len(C) else '?'; R.append(str(v))
            s=' , '.join(R)
        elif op in (0x87,0x81,0x8B,0x8C,0x83): o=al(o); s='%X'%u(o); s+=' '+(f.z(u(o)) if op in(0x8B,0x8C) else ''); o+=4
        elif op==0x9F: o=al(o); s=str(u(o)); o+=4
        elif op==0xA1: o=al(o); s='push %r'%f.z(u(o)); o+=4
        elif op in (0xA2,0xAE,0xAF,0xB0,0xB1,0xB2,0xB3): s='pushconst/call '+const(d[o],pool); o+=1
        elif op==0xA3: s='pushconst '+const(struct.unpack_from('<H',d,o)[0],pool); o+=2
        elif op in (0xA4,): o=al(o); s='getvar %r'%f.z(u(o)); o+=4
        elif op in (0xA5,0xA6,0xA7): o=al(o); s='member %r'%f.z(u(o)); o+=4
        elif op==0xB4: o=al(o); s='float %g'%struct.unpack_from('<f',d,o)[0]; o+=4
        elif op==0xB5: s='byte %d'%d[o]; o+=1
        elif op==0xB6: s='short %d'%struct.unpack_from('<h',d,o)[0]; o+=2
        elif op==0xB7: o=al(o); s='long %d'%u(o); o+=4
        elif op in (0xB9,): s='reg %d'%d[o]; o+=1
        print('%s%05X %02X %s %s'%(ind,a,op,N.get(op,''),s))
        if run.stop and o>=run.stop: return
run.stop=0
def run2(a,b,pool,ind):
    k=run.stop; run.stop=b; 
    if a<b: run(a,pool,ind)
    run.stop=k
for fi,it in enumerate(f.frames(f.entry)):
    for q in it:
        if f.u(q)==1: print('--- root frame',fi); run(f.u(q+4),None,'  ')
        if f.u(q)==8: print('--- init',f.u(q+4)); run(f.u(q+8),None,'  ')
for i,o in enumerate(f.chars):
    if i and o and f.u(o)==5:
        for fi,it in enumerate(f.frames(o)):
            for q in it:
                if f.u(q)==1: print('--- sprite',i,'frame',fi); run(f.u(q+4),None,'  ')
