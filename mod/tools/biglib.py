import os,struct
G=r'C:\Games\TLOTR - The Battle for Middle-Earth 2'
def index(p):
    with open(p,'rb') as h:
        hd=h.read(16)
        if hd[:4] not in (b'BIGF',b'BIG4'): return
        n,ix=struct.unpack('>II',hd[8:16]); t=h.read(max(0,ix-16)); o=0
        for i in range(n):
            a,s=struct.unpack_from('>II',t,o); z=t.index(b'\0',o+8); yield t[o+8:z].decode('latin1').lower().replace('/','\\'),a,s; o=z+1
def all_files():
    r=[]
    for d in (G,os.path.join(G,'lang')):
        for f in sorted(os.listdir(d)):
            if f.lower().endswith('.big'):
                p=os.path.join(d,f)
                for n,a,s in index(p): r.append((n,p,a,s))
    return r
def read(p,a,s):
    with open(p,'rb') as h: h.seek(a); return h.read(s)
