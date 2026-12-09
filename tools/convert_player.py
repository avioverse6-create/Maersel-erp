#!/usr/bin/env python3
"""Convert the supplied RenderWare ped DFF/TXD into a small GLES2-friendly mesh pack."""
import os, re, struct, zlib
from rwfury import Dff, Txd

ROOT="app/src/main/assets"
DFF=os.path.join(ROOT,"models/player/wmydrug.dff")
TXD=os.path.join(ROOT,"textures/player/wmydrug.txd")
OUT=os.path.join(ROOT,"models/player/player.meshbin")
TEXDIR=os.path.join(ROOT,"textures/player")

def safe_name(s):
    s=re.sub(r"[^a-zA-Z0-9_.-]+","_",s or "unnamed").strip("._")
    return (s or "unnamed")[:80]

def convert_point(x,y,z):
    # GTA San Andreas uses Z-up; the Android scene uses Y-up.
    return (x,z,-y)

def mat_mul(a,b):
    return [sum(a[r*4+k]*b[k*4+c] for k in range(4)) for r in range(4) for c in range(4)]

def convert_matrix(m):
    c=[1,0,0,0, 0,0,1,0, 0,-1,0,0, 0,0,0,1]
    ci=[1,0,0,0, 0,0,-1,0, 0,1,0,0, 0,0,0,1]
    return mat_mul(mat_mul(c,m),ci)

def png_write(path,w,h,rgba):
    # PNG scanlines use filter 0; RGBA8.
    raw=b"".join(b"\0"+rgba[y*w*4:(y+1)*w*4] for y in range(h))
    def chunk(tag,data):
        return struct.pack(">I",len(data))+tag+data+struct.pack(">I",zlib.crc32(tag+data)&0xffffffff)
    data=b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",w,h,8,6,0,0,0))+chunk(b"IDAT",zlib.compress(raw,6))+chunk(b"IEND",b"")
    with open(path,"wb") as f:f.write(data)

os.makedirs(TEXDIR,exist_ok=True)
dff=Dff.from_file(DFF)
txd=Txd.from_file(TXD)
texture_map={}
for tex in txd.textures:
    name=safe_name(tex.name).lower()+".png"
    mipmaps,has_alpha=tex.to_rgba()
    if not mipmaps: continue
    rgba=mipmaps[0]
    png_write(os.path.join(TEXDIR,name),tex.width,tex.height,rgba)
    texture_map[tex.name.lower()]=name

meshes=[m for m in dff.to_generic_meshes() if m.positions and m.indices]
if not meshes: raise SystemExit("DFF export produced no drawable meshes")
with open(OUT,"wb") as f:
    f.write(b"MSH1")
    f.write(struct.pack("<I",len(meshes)))
    for m in meshes:
        n=safe_name(m.name).encode("utf-8")
        tex=texture_map.get((m.texture_name or "").lower(),safe_name(m.texture_name).lower()+".png" if m.texture_name else "")
        t=tex.encode("utf-8")
        vc=len(m.positions)//3; ic=len(m.indices)
        if not m.texcoords or len(m.texcoords[0]) != vc*2:
            uv=[0.0,0.0]*vc
        else: uv=m.texcoords[0]
        # rwfury stores row-major transforms; write column-major for GLES.
        mat=m.transform if len(m.transform)==16 else [1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]
        mat=[mat[r*4+c] for c in range(4) for r in range(4)]
        f.write(struct.pack("<HHII",len(n),len(t),vc,ic));f.write(n);f.write(t)
        f.write(struct.pack("<16f",*mat))
        f.write(struct.pack(f"<{vc*3}f",*m.positions))
        f.write(struct.pack(f"<{vc*2}f",*uv))
        if vc > 65535 or any(i < 0 or i > 65535 for i in m.indices):
            raise SystemExit(f"Mesh {m.name!r} exceeds GLES2 16-bit index limits")
        f.write(struct.pack(f"<{ic}H",*m.indices))
print(f"Converted {len(meshes)} mesh/material parts to {OUT}")
print(f"Vertices: {sum(len(m.positions)//3 for m in meshes)}; triangles: {sum(len(m.indices)//3 for m in meshes)}")
print(f"Exported {len(texture_map)} TXD textures to {TEXDIR}")
