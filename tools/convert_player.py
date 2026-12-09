#!/usr/bin/env python3
"""Convert the supplied GTA RenderWare player, skin, TXD and IFP to mobile runtime packs."""
import math, os, re, struct, zlib
from rwfury import Dff, Txd, Ifp

ROOT="app/src/main/assets"
DFF=os.path.join(ROOT,"models/player/wmydrug.dff")
TXD=os.path.join(ROOT,"textures/player/wmydrug.txd")
IFP=os.path.join(ROOT,"animations/ped.ifp")
OUT=os.path.join(ROOT,"models/player/player.meshbin")
ANIM_OUT=os.path.join(ROOT,"models/player/player.animbin")
TEXDIR=os.path.join(ROOT,"textures/player")
FPS=30.0
CLIPS=("IDLE_stance","WALK_player","run_player")

def safe_name(s):
    s=re.sub(r"[^a-zA-Z0-9_.-]+","_",s or "unnamed").strip("._")
    return (s or "unnamed")[:80]

def mm(a,b):
    return [sum(a[r*4+k]*b[k*4+c] for k in range(4)) for r in range(4) for c in range(4)]

C=[1,0,0,0, 0,0,1,0, 0,-1,0,0, 0,0,0,1]
CI=[1,0,0,0, 0,0,-1,0, 0,1,0,0, 0,0,0,1]
def basis(m):
    return mm(mm(C,m),CI)
def colmajor(m):
    return [m[r*4+c] for c in range(4) for r in range(4)]
def frame_matrix(frame, bind_position=None, has_translation=True):
    m=list(frame.to_matrix())
    if not has_translation and bind_position is not None:
        m[3],m[7],m[11]=bind_position
    return basis(m)
def bind_matrix(frame):
    r=frame.rotation_matrix
    m=[r[0],r[1],r[2],frame.position[0],
       r[3],r[4],r[5],frame.position[1],
       r[6],r[7],r[8],frame.position[2],
       0,0,0,1]
    return basis(m)
def png_write(path,w,h,rgba):
    raw=b"".join(b"\0"+rgba[y*w*4:(y+1)*w*4] for y in range(h))
    def chunk(tag,data):
        return struct.pack(">I",len(data))+tag+data+struct.pack(">I",zlib.crc32(tag+data)&0xffffffff)
    data=b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",w,h,8,6,0,0,0))+chunk(b"IDAT",zlib.compress(raw,6))+chunk(b"IEND",b"")
    with open(path,"wb") as f:f.write(data)

os.makedirs(TEXDIR,exist_ok=True)
dff=Dff.from_file(DFF)
txd=Txd.from_file(TXD)
ifp=Ifp.from_file(IFP)
texture_map={}
for tex in txd.textures:
    name=safe_name(tex.name).lower()+".png"
    mipmaps,has_alpha=tex.to_rgba()
    if not mipmaps: continue
    png_write(os.path.join(TEXDIR,name),tex.width,tex.height,mipmaps[0])
    texture_map[tex.name.lower()]=name

skinned_geometries=[g for g in dff.geometries if g.skin]
if len(skinned_geometries)!=1:
    raise SystemExit(f"Expected one skinned player geometry, found {len(skinned_geometries)}")
skin=skinned_geometries[0].skin
hanim=dff.get_hanim_bones()
if not hanim: raise SystemExit("DFF HAnim hierarchy is missing")
hanim=sorted(hanim,key=lambda b:b.node_index)
if len(hanim)!=skin.num_bones: raise SystemExit(f"HAnim has {len(hanim)} bones but SkinPLG has {skin.num_bones}")
# SkinPLG vertex indices and inverse-bind matrices address bones by HAnim node_index,
# not by the incidental order in the Python list. Build every array in that exact index space.
skin_indices=[b.node_index for b in hanim]
if sorted(skin_indices)!=list(range(skin.num_bones)):
    raise SystemExit(f"HAnim node_index values are not a contiguous SkinPLG palette: {skin_indices}")
node_to_bone={b.node_id:b.node_index for b in hanim}
frame_to_bone={}
bone_frames=[None]*skin.num_bones
for b in hanim:
    fi=dff.get_hanim_frame_index(b.node_id)
    if fi is None: raise SystemExit(f"No DFF frame for HAnim node {b.node_id}")
    frame_to_bone[fi]=b.node_index
    bone_frames[b.node_index]=dff.frames[fi]
parents=[-1]*skin.num_bones
bind_local=[None]*skin.num_bones
inverse_bind=[None]*skin.num_bones
for b in hanim:
    i=b.node_index
    fr=bone_frames[i]
    parents[i]=frame_to_bone.get(fr.parent,-1)
    bind_local[i]=bind_matrix(fr)
    if i>=len(skin.inverse_matrices): raise SystemExit("SkinPLG inverse bind matrix array is incomplete")
    inverse_bind[i]=basis(list(skin.inverse_matrices[i]))
if any(x is None for x in bone_frames+bind_local+inverse_bind):
    raise SystemExit("HAnim palette contains an unmapped bone slot")

meshes=[m for m in dff.to_generic_meshes() if m.positions and m.indices]
if not meshes: raise SystemExit("DFF export produced no drawable meshes")
with open(OUT,"wb") as f:
    f.write(b"MSH2")
    f.write(struct.pack("<II",len(hanim),len(meshes)))
    bones_by_index=[None]*len(hanim)
    for bone in hanim: bones_by_index[bone.node_index]=bone
    for i,bone in enumerate(bones_by_index):
        f.write(struct.pack("<iI",parents[i],bone.node_id))
        f.write(struct.pack("<16f",*colmajor(bind_local[i])))
        f.write(struct.pack("<16f",*colmajor(inverse_bind[i])))
    for m in meshes:
        n=safe_name(m.name).encode("utf-8")
        tex=texture_map.get((m.texture_name or "").lower(),safe_name(m.texture_name).lower()+".png" if m.texture_name else "")
        t=tex.encode("utf-8")
        vc=len(m.positions)//3; ic=len(m.indices)
        if vc>65535 or any(i<0 or i>65535 for i in m.indices):
            raise SystemExit(f"Mesh {m.name!r} exceeds GLES2 16-bit index limits")
        if not m.texcoords or len(m.texcoords[0])!=vc*2: uv=[0.0,0.0]*vc
        else: uv=m.texcoords[0]
        if len(m.bone_indices)!=vc*4 or len(m.bone_weights)!=vc*4:
            raise SystemExit(f"Mesh {m.name!r} has no complete four-weight skinning data")
        mat=m.transform if len(m.transform)==16 else [1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]
        mat=colmajor(basis(mat))
        f.write(struct.pack("<HHII",len(n),len(t),vc,ic));f.write(n);f.write(t)
        f.write(struct.pack("<16f",*mat))
        positions=[]
        for k in range(0,len(m.positions),3):
            x,y,z=m.positions[k:k+3];positions.extend((x,z,-y))
        f.write(struct.pack(f"<{vc*3}f",*positions))
        f.write(struct.pack(f"<{vc*2}f",*uv))
        f.write(struct.pack(f"<{ic}H",*m.indices))
        # SkinPLG stores per-vertex indices into its compact used_bone_indices
        # table. Resolve those entries to the actual HAnim/SkinPLG bone palette.
        remapped_bone_indices=[]
        used_palette=skin.used_bone_indices
        if not used_palette:
            raise SystemExit("SkinPLG compact used_bone_indices table is empty")
        if any(b < 0 or b >= skin.num_bones for b in used_palette):
            raise SystemExit(f"SkinPLG used_bone_indices contains an invalid HAnim bone: {used_palette}")
        if len(set(used_palette)) != len(used_palette):
            raise SystemExit("SkinPLG used_bone_indices contains duplicate bone entries")
        for palette_slot in m.bone_indices:
            if palette_slot < 0 or palette_slot >= len(used_palette):
                raise SystemExit(f"Mesh {m.name!r} references invalid SkinPLG palette slot {palette_slot} (table has {len(used_palette)} entries)")
            actual_bone=used_palette[palette_slot]
            if actual_bone >= skin.num_bones:
                raise SystemExit(f"Mesh {m.name!r} resolves to invalid bone index {actual_bone}")
            remapped_bone_indices.append(actual_bone)
        if any(x<0 or x>255 for x in remapped_bone_indices): raise SystemExit("Bone index outside uint8 range")
        f.write(struct.pack(f"<{vc*4}B",*remapped_bone_indices))
        # Reject corrupt/empty vertex influences instead of emitting a mesh that
        # can collapse or explode when the runtime applies the skeleton matrices.
        for vertex in range(vc):
            weights=m.bone_weights[vertex*4:vertex*4+4]
            if any(not math.isfinite(w) or w < 0.0 for w in weights):
                raise SystemExit(f"Mesh {m.name!r} vertex {vertex} has invalid skin weights: {weights}")
            if sum(weights) < 0.999 or sum(weights) > 1.001:
                raise SystemExit(f"Mesh {m.name!r} vertex {vertex} skin weights do not sum to 1: {weights}")
        f.write(struct.pack(f"<{vc*4}f",*m.bone_weights))
print(f"Player mesh: {len(meshes)} parts, {sum(len(m.positions)//3 for m in meshes)} vertices, {len(hanim)} bones, {len(texture_map)} textures")

# Export three locomotion states as sampled local bone matrices. Runtime interpolates
# these matrices and performs four-weight CPU skinning; this avoids GPU bone limits on GLES2.
animations=[]
for clip_name in CLIPS:
    anim=ifp.get_animation(clip_name)
    if anim is None: raise SystemExit(f"Required IFP clip is missing: {clip_name}")
    duration=max(anim.duration,1.0/FPS)
    frame_count=max(2,int(math.ceil(duration*FPS))+1)
    tracks={}
    for obj in anim.objects:
        bid=obj.resolved_bone_id
        if bid in node_to_bone: tracks[node_to_bone[bid]]=obj
    samples=[]
    for frame_index in range(frame_count):
        t=min(duration,frame_index/FPS)
        local=[list(m) for m in bind_local]
        for bone_index,obj in tracks.items():
            sampled=obj.sample(t)
            if sampled is None: continue
            # Child IFP tracks normally carry rotation only: preserve DFF bind translation.
            local[bone_index]=frame_matrix(sampled,bone_frames[bone_index].position,obj.has_translation)
        samples.extend(colmajor(m) for m in local)
    animations.append((clip_name,duration,frame_count,samples,len(tracks)))
with open(ANIM_OUT,"wb") as f:
    f.write(b"ANM1")
    f.write(struct.pack("<II",len(hanim),len(animations)))
    for name,duration,frame_count,samples,track_count in animations:
        n=name.encode("ascii")
        f.write(struct.pack("<HHfI",len(n),track_count,duration,frame_count))
        f.write(n)
        for matrix in samples: f.write(struct.pack("<16f",*matrix))
for name,duration,frame_count,samples,track_count in animations:
    print(f"Animation {name}: {frame_count} samples, {track_count}/{len(hanim)} bone tracks, {duration:.3f}s")
print(f"Wrote {OUT} and {ANIM_OUT}")
