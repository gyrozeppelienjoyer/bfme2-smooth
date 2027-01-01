# Puts the sharper pictures into one file for the mod.
# Usage: python make_ui_pack.py <folder with original files> <folder with .dds files> <output .pak>
import os,struct,sys,zlib
src,dds,out=sys.argv[1:4]; E=[]
for f in sorted(os.listdir(src)):
    p=os.path.join(dds,f[:16]+'.dds')
    if not os.path.exists(p): print('missing',f); continue
    o=open(os.path.join(src,f),'rb').read(); h,w=struct.unpack('<II',open(p,'rb').read(20)[12:20])
    E.append((len(o),zlib.crc32(o[:2048]),zlib.crc32(o),p,w,h))
E.sort(); pos=16+32*len(E); table=b''
for s,a,b,p,w,h in E:
    n=os.path.getsize(p); table+=struct.pack('<8I',s,a,b,pos,n,w,h,0); pos+=n
assert pos<2**32
with open(out,'wb') as f:
    f.write(struct.pack('<8sII',b'B2SMUI1',len(E),0)+table)
    for e in E: f.write(open(e[3],'rb').read())
print(len(E),'pictures,',pos>>20,'MB')
