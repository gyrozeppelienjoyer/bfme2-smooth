# Step 1 of 3 for the world textures: export them, without UI pictures, normal maps and other data that isn't a picture.
# Run in an empty work folder that has world/in and world/dds. Argument: the finished UI pack.
# Then: upscale_world.exe world/list.txt world/in world/dds, then make_pack.py.
import sys,re,zlib,struct; sys.path.insert(0,sys.path[0])
from biglib import *
F=all_files()
ui=set()
d=open(sys.argv[1],'rb').read(16+32*20000); n=struct.unpack('<I',d[8:12])[0]
for i in range(n): s,h,c=struct.unpack('<3I',d[16+32*i:28+32*i]); ui.add((s,c))
normal=set(); roads=set()
for name,p,a,s in F:
    if name.endswith('.w3d'):
        for m in re.finditer(rb'(?i)(?:NormalMap|BumpTexture|PcaNoiseTexture|WaterPCATexture\d|ShroudTexture)\0.{0,8}?([\w \-]{2,60})\.(?:tga|dds)\0',read(p,a,s),re.S): normal.add(m.group(1).decode('latin1').lower())
    if name.endswith('roads.ini'):
        for m in re.finditer(r'(?mi)^\s*Texture\s*=\s*([^;\r\n]+?)\.(?:tga|dds)',read(p,a,s).decode('latin1')): roads.add(m.group(1).strip().lower())
from collections import Counter
why=Counter(); seen=set(); L=open('world/list.txt','w'); tot=0
for name,p,a,s in F:
    b,_,e=name.split('\\')[-1].rpartition('.')
    if e not in('dds','tga') or not name.startswith('art\\'): continue
    if name.startswith('art\\terrain\\') and b not in roads and not b.startswith(('tb','ex')): why['ground tile, done while playing']+=1; continue
    if re.search(r'_nrm|_nm$|_norm|bump|_vol$|^lut|noise|shroud|pca|_spec$|minimap|^mask|mask$',b) or b in normal: why['not a picture']+=1; continue
    x=read(p,a,s)
    if len(x)<64: continue
    w,h=struct.unpack('<HH',x[12:16]) if e=='tga' else struct.unpack('<II',x[12:20])[::-1]
    if e=='tga' and x[2] not in(2,10): why['odd format']+=1; continue
    if min(w,h)<16 or w&(w-1) or h&(h-1): why['odd size']+=1; continue
    if max(w,h)>512: why['already large']+=1; continue
    c=zlib.crc32(x)
    if (len(x),c) in ui: why['in the UI pack']+=1; continue
    k='%08x%08x'%(c,len(x))
    if k in seen: why['double']+=1; continue
    seen.add(k); open('world/in/%s.%s'%(k,e),'wb').write(x); tot+=len(x); L.write('%s %s %s\n'%(k,e,b.replace(' ','_')))
print(len(seen),'textures',tot>>20,'MB; left out:',dict(why))
