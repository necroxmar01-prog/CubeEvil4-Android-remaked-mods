"""Belt gear under the jacket: whatever of the belt parts lies outside the jacket goes under it, with the jacket's weights near."""
from rd import *
import skin_slim as S
from scipy.spatial import cKDTree
src,out=sys.argv[1:]
a,E=load(src)
MATS={1,2,4,5,6,7,9}
# the jacket's outer surface sampled densely
T=np.concatenate([c[1] for c in B.model_corners(E[6])]).astype(float)
T=T[(T[...,1].min(1)<1230)&(T[...,1].max(1)>950)&(np.abs(T[...,0]).max(1)<330)]
rng=np.random.default_rng(1); ar=np.linalg.norm(np.cross(T[:,1]-T[:,0],T[:,2]-T[:,0]),axis=1); k=rng.choice(len(T),120000,p=ar/ar.sum()); r=rng.random((120000,2)); m=r.sum(1)>1; r[m]=1-r[m]
C=T[k,0]+r[:,:1]*(T[k,1]-T[k,0])+r[:,1:]*(T[k,2]-T[k,0])
ang=lambda P:np.arctan2(P[:,0],P[:,2]); rad=lambda P:np.hypot(P[:,0],P[:,2])
na,ny=360,80; ia=((ang(C)+np.pi)/(2*np.pi)*na).astype(int)%na; iy=((C[:,1]-960)/4).astype(int)
R=np.full((na,ny),np.inf); ok=(iy>=0)&(iy<ny)
np.minimum.at(R,(ia[ok],iy[ok]),rad(C)[ok])   # inner side
P=G.positions(E[0]).astype(float); cut=0; kept=[]
for p,tris in S.part_lists(E[0]):  # the thigh straps' tops: under the hem, they came through when a leg lifts
    k=[t for t in tris if not (E[0][p+0xC]==9 and min(P[r[0]][1] for r in t)>1012 and max(abs(P[r[0]][0]) for r in t)>48)]; cut+=len(tris)-len(k); kept.append(k)
E[0]=S.rebuild(E[0],kept); print('strap triangles under the hem dropped',cut)
P=G.positions(E[0]).astype(float); b=bytearray(E[0]); n=0; big=0
use=set()
for p,tris in S.part_lists(E[0]):
    if E[0][p+0xC] in MATS: use|={q[0] for t in tris for q in t}
for i in use:
    y=P[i,1]; j=int((y-960)/4)
    if not 1000<y<1185 : continue
    h=int((np.arctan2(P[i,0],P[i,2])+np.pi)/(2*np.pi)*na)%na
    w=R[np.ix_([(h+d)%na for d in(-1,0,1)],range(max(j-2,0),min(j+3,ny)))].min()
    if not np.isfinite(w): continue
    rr=np.hypot(P[i,0],P[i,2])
    if rr>w-9: f=(w-9)/rr; G.set_position(b,i,(P[i,0]*f,y,P[i,2]*f)); n+=1; big=max(big,rr-w+9)
print('belt points under the jacket',n,'most',round(big)); E[0]=bytes(b)
bb=U.build_body(E,a.types); open(out,'wb').write(U.build_archive(a,bb)); print(len(bb))
