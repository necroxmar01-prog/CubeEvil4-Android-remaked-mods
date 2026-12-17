#!/usr/bin/env python3
# Usage: skin_head_morph.py SKIN.drs OUT.drs DUMP_DIR [FACE_TEXTURE_INDEX] (DUMP_DIR: re_mesh_dump of the new head). Skins and mod files never go into the repository.
# The skin's head (entry 2) reshaped into another Remake head (a re_mesh_dump of its Face_mat, the same UV layout):
# each face vertex to the new head's point at its texture coordinate (similarity-fitted into the skin's space); the
# crown under the hair and the neck in the collar stay; the eyes and mouth parts follow the face around them,
# the lids and lips next to them keep their shape.
import sys,struct; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import numpy as np, uhd_skin_convert as U, skin_graft as G, skin_face as F
from pathlib import Path
from scipy.spatial import cKDTree
skin,out,dump=sys.argv[1:4]; FACE=int(sys.argv[4]) if len(sys.argv)>4 else 5
arc=U.Archive(open(skin,'rb').read(),'>'); ents=[arc.entry(i) for i in range(len(arc.offsets))]
blob=ents[2]; u=lambda o: struct.unpack_from(">I",blob,o)[0]
clr=bool(u(0x20)&0x80000000); tex=u(0x10); sc=256.0 if clr else 32768.0; per=4 if clr else 3
P=G.positions(blob).astype(np.float64)
uvsum={}; 
p=u(0x1C)
for _ in range(struct.unpack_from(">H",blob,0x1A)[0]):
    size,mat=u(p+0x18),blob[p+0xC]; s,e=p+0x20,p+0x20+size
    while s<e and blob[s]!=0:
        cnt=struct.unpack_from(">H",blob,s+1)[0]
        for k in range(cnt):
            v=struct.unpack_from(">%dH"%per,blob,s+3+k*per*2)
            if mat==FACE:
                uv=np.array(struct.unpack_from(">hh" if clr else ">HH",blob,tex+v[-1]*4))/sc
                uvsum.setdefault(v[0],[]).append(uv)
        s+=3+cnt*per*2
    p=e
fi=np.array(sorted(uvsum)); fuv=np.array([np.mean(uvsum[i],0) for i in fi])
# the new head: its UV triangles, a point per uv by barycentric lookup
NP=np.fromfile(f'{dump}/Face_mat.P',np.float32).reshape(-1,3).astype(np.float64)*1000.0
NT=np.fromfile(f'{dump}/Face_mat.T',np.float32).reshape(-1,2).astype(np.float64)
NTri=np.fromfile(f'{dump}/Face_mat.tri',np.int32).reshape(-1,3)
cent=NT[NTri].mean(1); tree=cKDTree(cent)
def lookup(q):
    _,cand=tree.query(q,k=12)
    for t in cand:
        a,b,c=NT[NTri[t]]; m=np.array([b-a,c-a]).T
        try: l=np.linalg.solve(m,q-a)
        except np.linalg.LinAlgError: continue
        w=np.array([1-l.sum(),l[0],l[1]])
        if (w>=-0.05).all(): return w@NP[NTri[t]]
    return None
tgt=[];ok=[]
for i,q in zip(fi,fuv):
    r=lookup(q); ok.append(r is not None); tgt.append(r if r is not None else np.zeros(3))
ok=np.array(ok); tgt=np.array(tgt); print('face vertices',len(fi),'found on the new head',ok.sum())
# similarity fit (Umeyama) on the face proper (between the neck and the crown)
src=tgt[ok]; dst=P[fi[ok]]; band=(dst[:,1]>1640)&(dst[:,1]<1780)
A,B=src[band],dst[band]; ma,mb=A.mean(0),B.mean(0); H=(A-ma).T@(B-mb); Uu,S,Vt=np.linalg.svd(H); D=np.eye(3); D[2,2]=np.sign(np.linalg.det(Vt.T@Uu.T))
R=Vt.T@D@Uu.T; s=(S*np.diag(D)).sum()/((A-ma)**2).sum(); t=mb-s*R@ma
new=(s*(R@tgt.T)).T+t
print('fit: scale %.3f, mean error %.1f mm'%(s,np.linalg.norm(((s*(R@A.T)).T+t)-B,axis=1).mean()))
y=P[fi,1]; w=np.clip((1785-y)/30,0,1)*np.clip((y-1615)/25,0,1)*ok   # the crown and the neck stay
far=np.linalg.norm(new-P[fi],axis=1); w=w*np.clip((30-far)/10,0,1)   # a seam or overlap of the UVs: no move
print('vertices too far (UV seams) left: %d'%(far>30).sum())
others=np.setdiff1d(np.arange(len(P)),fi)
# the eyelids around the eyeballs and lashes, and the lips around the mouth's inside, keep their shape: a lid of the new
# head closes over the old eyeball (it showed through the eye as skin-coloured shards); the move fades in 6..20 mm away
near,_=cKDTree(P[others]).query(P[fi]); w=w*np.clip((near-6)/14,0,1)
print('kept by the eyes and mouth: %d'%(near<20).sum())
Pn=P.copy(); Pn[fi]=P[fi]+(new-P[fi])*w[:,None]
# the other parts (eyes, mouth inside, lashes) moved with the face around them
d=(Pn[fi]-P[fi]); kt=cKDTree(P[fi])
dist,nb=kt.query(P[others],k=8); ww=1/(dist+1.0); Pn[others]=P[others]+(d[nb]*ww[:,:,None]).sum(1)/ww.sum(1)[:,None]
print('moved: face %.1f mm mean (max %.1f), the others %.1f mm mean'%(np.linalg.norm(Pn[fi]-P[fi],axis=1).mean(),np.linalg.norm(Pn[fi]-P[fi],axis=1).max(),np.linalg.norm(Pn[others]-P[others],axis=1).mean()))
ents[2]=F.set_positions(blob,Pn)
body=U.build_body(ents,arc.types); Path(out).parent.mkdir(parents=True,exist_ok=True); Path(out).write_bytes(U.build_archive(arc,body)); print(out,len(body))
