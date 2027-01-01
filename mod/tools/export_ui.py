# Step 1 of 3: export the UI pictures (everything used by mapped images, plus all menu and HUD pictures).
# Run in an empty work folder that has up/in and up/dds. Then: upscale.exe up/list.txt up/in up/dds, then make_ui_pack.py.
import sys,re,zlib; sys.path.insert(0,sys.path[0])
from biglib import *
F=all_files(); tex={}
for n,p,a,s in F:
    b=n.split('\\')[-1]
    if n.startswith('art\\') and b.rsplit('.',1)[-1] in('tga','dds'): tex.setdefault(b.rsplit('.',1)[0],[]).append((b,p,a,s))
cells={}
for n,p,a,s in F:
    if 'mappedimages' not in n: continue
    for m in re.finditer(r'^\s*MappedImage\s+(\S+)(.*?)^\s*End\b',read(p,a,s).decode('latin1'),re.S|re.I|re.M):
        g=dict((k.lower(),v.strip()) for k,v in re.findall(r'(\w+)\s*=\s*([^\r\n;]*)',m.group(2)))
        try: c=tuple(int(x) for x in re.findall(r':\s*(-?\d+)',g['coords'])); w=int(g['texturewidth']); h=int(g['textureheight'])
        except Exception: continue
        if len(c)==4: cells.setdefault(g['texture'].lower().rsplit('.',1)[0],set()).add((w,h)+c)
L=[]
for t,c in cells.items():
    for b,p,a,s in tex.get(t,[]): L.append((b,read(p,a,s),sorted(c)))
d=os.path.join(G,'apt')
for f in sorted(os.listdir(d)):
    for n,a,s in index(os.path.join(d,f)):
        if n.endswith('.tga'): L.append((n.split('\\')[-1],read(os.path.join(d,f),a,s),[]))
seen=set(); m=open('up/list.txt','w'); tot=0
for b,x,c in L:
    k='%08x%08x'%(zlib.crc32(x),len(x))
    if k in seen: continue
    seen.add(k); e=b.rsplit('.',1)[1]; open('up/in/%s.%s'%(k,e),'wb').write(x); tot+=len(x)
    m.write('%s %s %s %d'%(k,e,b.rsplit('.',1)[0].replace(' ','_'),len(c))+''.join(' %d %d %d %d %d %d'%q for q in c)+'\n')
m.close(); print(len(seen),'pictures',tot//2**20,'MB')
