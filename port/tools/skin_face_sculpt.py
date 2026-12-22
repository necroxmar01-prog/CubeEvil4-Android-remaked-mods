#!/usr/bin/env python3
"""A skin's own head mesh sculpted towards another face, point to point through the texture plan both share (DevJunior,
22.12.2026: "preferiría que uses esta cara de base y vayas modificando el modelo 3D"; the face of 2005 on the head of his
"Leon Clásico Musculoso"). Points, weights and face shapes stay the skin's; the normals are made anew.

    skin_face_sculpt.py SKIN.drs OUT.drs --face DUMP/Face_mat [--amount 1.0] [--texture 23]

--face: a RE4 Remake face mesh dumped as DUMP/Face_mat.P (f32 x 3), .T (f32 x 2), .tri (i32 x 3).
Skins and mod files never go into the repository."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_graft as G  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

REMAKE = (998.0, np.array([0.03, 52.52, -32.64]))  # the remake's metres -> the skin's units (by the eyeballs)
unit=lambda v:v/np.maximum(np.linalg.norm(v,axis=-1,keepdims=True),1e-9)
def idx(m,tex=None):
    per=4 if struct.unpack_from('>I',m,0x20)[0]&0x80000000 else 3; T=[]
    for p in G.parts(m):
        if tex is not None and m[p+0xC]!=tex: continue
        s=p+0x20;e=s+struct.unpack_from('>I',m,p+0x18)[0]
        while s<e and m[s]!=0:
            op,k=m[s],struct.unpack_from('>H',m,s+1)[0]; r=np.frombuffer(m,'>u2',k*per,s+3).reshape(k,per)[:,[0,1,per-1]].astype(int); s+=3+k*per*2
            if op==0x98: T+=[(r[j],r[j+1],r[j+2]) if j%2==0 else (r[j+1],r[j],r[j+2]) for j in range(k-2)]
            elif op==0x90: T+=[tuple(r[j:j+3]) for j in range(0,k-2,3)]
            elif op==0x80: T+=[x for j in range(0,k-3,4) for x in((r[j],r[j+1],r[j+2]),(r[j],r[j+2],r[j+3]))]
            elif op==0xA0: T+=[(r[0],r[j],r[j+1]) for j in range(1,k-1)]
    return np.array(T)   # tri, corner, (pos, normal, uv)
def uvs(m,n): return np.frombuffer(m,'>i2',2*n,struct.unpack_from('>I',m,0x10)[0]).reshape(-1,2)/256.
def sculpt(head,face,skin,amount=1.0):
    """face: (points, uv, triangles) of the reference"""
    P=G.positions(head); T=idx(head,skin); uv=uvs(head,T[...,2].max()+1); Q,ruv,F=face; R=np.stack([F,F,F],-1)
    g=8; b=np.array([(i,j,g-i-j) for i in range(g+1) for j in range(g+1-i)],float)/g
    S=np.einsum('kb,fbc->fkc',b,Q[R[...,0]]).reshape(-1,3); Su=np.einsum('kb,fbc->fkc',b,ruv[R[...,2]]).reshape(-1,2)
    t=cKDTree(Su); D=np.zeros_like(P); W=np.zeros(len(P)); pairs=np.unique(T.reshape(-1,3)[:,[0,2]],axis=0)
    d,j=t.query(uv[pairs[:,1]],k=24); three=np.linalg.norm(S[j]-P[pairs[:,0]][:,None],axis=2)
    cost=three+d*1500; a=cost.argmin(1); r=np.arange(len(pairs)); ok=(d[r,a]<.012)&(three[r,a]<30)
    print('points',len(pairs),'matched',ok.mean().round(3),'distance median',np.median(three[r,a][ok]).round(2))
    for (v,_),o,jj,aa in zip(pairs,ok,j,a):
        if o: D[v]+=S[jj[aa]]-P[v]; W[v]+=1
    D[W>0]/=W[W>0][:,None]; vs=np.unique(T[...,0]); has=vs[W[vs]>0]
    # smooth away the odd outlier, fill what found no partner
    k=cKDTree(P[has]); dd,j=k.query(P[has],k=9); med=np.median(D[has][j],axis=1); bad=np.linalg.norm(D[has]-med,axis=1)>2.2; E=D[has].copy(); E[bad]=med[bad]; print('outliers',bad.sum())
    g=np.exp(-(dd/3.2)**2); E=(E[j]*g[...,None]).sum(1)/g.sum(1)[:,None]*.6+E*.4
    rest=np.setdiff1d(np.arange(len(P)),has); D[has]=E; dd,j=k.query(P[rest],k=10); g=np.exp(-(dd/7.)**2)+1e-7; D[rest]=(E[j]*g[...,None]).sum(1)/g.sum(1)[:,None]
    other=np.setdiff1d(np.arange(len(P)),vs)
    for s in (-1,1):          # an eyeball moves whole, with its lids
        e=other[(P[other][:,0]*s>8)&(P[other][:,1]>1712)&(P[other][:,2]>45)]; ring=has[(np.hypot((P[has][:,0]*s-28)/22,(P[has][:,1]-1722)/11)<1.2)&(P[has][:,2]>60)]
        if len(e): D[e]=np.median(D[ring],axis=0); print('eye',s,D[e[0]].round(2),len(e))
    return P,P+D*amount,T,vs
def write(head,P0,P1,T):
    o=bytearray(head); [G.set_position(o,int(i),P1[i]) for i in np.where(np.abs(P1-P0).max(1)>.02)[0]]
    A=idx(head); I=T[...,0]; sp=np.unique(np.round(P0,1),axis=0,return_inverse=True)[1].reshape(-1)
    def vn(P):
        q=P[I]; f=np.cross(q[:,1]-q[:,0],q[:,2]-q[:,0]); M=np.zeros((sp.max()+1,3)); [np.add.at(M,sp[I[:,k]],f) for k in range(3)]; return unit(M[sp])
    N0,N1=vn(P0),vn(P1); fl=struct.unpack_from('>I',head,0x20)[0]; s8=bool(fl&0x20000000); form,step,un=('>3b',4,64) if s8 else ('>3h',8,16384); no=struct.unpack_from('>I',head,0x34)[0]
    old=lambda i:np.array(struct.unpack_from(form,head,no+step*i),float); pr=np.unique(T.reshape(-1,3)[:,:2],axis=0)
    sg=np.sign(np.median([(old(n)@N0[v]) for v,n in pr[::7]])); acc={}
    for v,n in pr: acc.setdefault(n,[]).append(v)
    k=0
    for n,v in acc.items():
        a=old(n); L=np.linalg.norm(a); 
        if L<1: continue
        inside=(a/L)@(sg*N0[v].mean(0))<.1     # the mouth's dark inside stays dark
        if inside: k+=1; continue
        struct.pack_into(form,o,no+step*n,*(int(x) for x in np.rint(unit(sg*N1[v].mean(0))*un*.99)))
    print('normals kept inside the mouth',k); return bytes(o)
def main():
    ap=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("skin"); ap.add_argument("out"); ap.add_argument("--face",required=True)
    ap.add_argument("--amount",type=float,default=1.0); ap.add_argument("--texture",type=int,default=23)
    o=ap.parse_args(); k,shift=REMAKE
    face=(np.fromfile(o.face+".P","f4").reshape(-1,3)*k+shift,np.fromfile(o.face+".T","f4").reshape(-1,2).astype(float),
          np.fromfile(o.face+".tri","i4").reshape(-1,3))
    a=U.Archive(Path(o.skin).read_bytes(),">"); e=[a.entry(i) for i in range(len(a.offsets))]
    P0,P1,T,vs=sculpt(e[2],face,o.texture,o.amount); print("moved",np.median(np.linalg.norm(P1-P0,axis=1)[vs]).round(2))
    e[2]=write(e[2],P0,P1,T); Path(o.out).write_bytes(U.build_archive(a,U.build_body(e,a.types)))


if __name__=="__main__":
    main()
