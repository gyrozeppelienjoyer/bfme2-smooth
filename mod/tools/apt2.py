# apt2.py FILM [depth] : the structure of an interface film
import sys,os,struct; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import biglib
A=biglib.G+r'\apt'
def load(name):
    r={}
    for k,a,s in biglib.index(os.path.join(A,name+'.big')): r[k.split('\\')[-1]]=(a,s)
    g=lambda e:next(biglib.read(os.path.join(A,name+'.big'),*v) for k,v in r.items() if k.endswith(e) )
    return g('.apt'),g('.const'),r
T={1:'shape',2:'edittext',3:'font',4:'button',5:'sprite',6:'sound',7:'image',8:'morph',9:'movie',10:'text',11:'video'}
class Film:
    def __init__(s,name):
        s.name=name; s.d,s.c,s.files=load(name)
        s.entry=struct.unpack_from('<I',s.c,20)[0]; d=s.d; u=s.u
        o=s.entry; s.type=u(o); assert u(o+4)==0x09876543,(hex(o),hex(u(o+4)))
        s.nf,s.pf,_,s.nc,s.pc,s.w,s.h,s.ms,s.ni,s.pi,s.ne,s.pe=struct.unpack_from('<12I',d,o+8)
        s.chars=[u(s.pc+4*i) for i in range(s.nc)]
        s.imports={u(s.pi+16*i+8):(s.z(u(s.pi+16*i)),s.z(u(s.pi+16*i+4))) for i in range(s.ni)}
        s.exports={u(s.pe+8*i+4):s.z(u(s.pe+8*i)) for i in range(s.ne)}
    def u(s,o): return struct.unpack_from('<I',s.d,o)[0]
    def z(s,o): return s.d[o:s.d.index(b'\0',o)].decode('latin1') if o else ''
    def frames(s,o,n=None):
        n,p=(s.u(o+8),s.u(o+12)); R=[]
        for i in range(n):
            k,q=s.u(p+8*i),s.u(p+8*i+4); R.append([s.u(q+4*j) for j in range(k)])
        return R
    def place(s,o):
        fl=s.u(o+4)&0xFFFFFF; dep,ch=struct.unpack_from('<ii',s.d,o+8); m=struct.unpack_from('<6f',s.d,o+16)
        name=s.z(s.u(o+52)) if fl&32 else ''
        return fl,dep,ch,(m if fl&4 else None),name
    def kind(s,i):
        if i in s.imports: return 'import %s/%s'%s.imports[i]
        o=s.chars[i]; return T.get(s.u(o),'?') if o else 'none'
    def box(s,i):
        if i<len(s.chars) and s.chars[i]:
            o=s.chars[i]
            if s.u(o) in (1,2): return tuple(round(v) for v in struct.unpack_from('<4f',s.d,o+8))
    def show(s,o,depth,ind=''):
        for fi,it in enumerate(s.frames(o)):
            for q in it:
                t=s.u(q)
                if t==2: print('%sframe %d "%s"'%(ind,fi,s.z(s.u(q+4))))
                if t==3:
                    fl,dep,ch,m,n=s.place(q)
                    if not fl&2: continue
                    print('%sf%d d%d #%d %s %s %s %s %s'%(ind,fi,dep,ch,s.kind(ch),n,'at %.0f,%.0f'%m[4:] if m else '', '' if not m or abs(m[0]-1)+abs(m[3]-1)<.01 else 'x%.2f,%.2f'%(m[0],m[3]),s.box(ch) or ''))
                    if depth>0 and ch not in s.imports and s.kind(ch)=='sprite': s.show(s.chars[ch],depth-1,ind+'    ')
if __name__=='__main__':
    f=Film(sys.argv[1]); print(f.name,'size',f.w,f.h,'ms/frame',f.ms,'frames',f.nf,'characters',f.nc); print('files',len(f.files)); print('imports',sorted({v[0] for v in f.imports.values()}))
    f.show(f.entry,int(sys.argv[2]) if len(sys.argv)>2 else 1)
