from rd import *
import struct
from pathlib import Path
from tools.motion import modelbin, evalhost, fcv
import re9_finisher_pack as RP, long_weapon_reloads as LW
def moves():
    r,e,_=LW.read_move(Path('/tmp/rj/m/melee/move.dat')); return {x[0]:e[struct.unpack_from('>BBH',x)[2]] for x in r}
def posed(E,ents,data,frame,pal=PAL,ik=False):
    m=modelbin.parse(E[0]); _,rest=RP.fk(m,({},np.array(m.parts[0].pos)))
    fr=evalhost.Player(m,fcv.parse(data),ik=ik).frame(frame); R=[];X=np.array(fr.world,float)
    for i in range(m.n_parts):
        h=np.array(fr.mat[i]).reshape(3,4)[:,:3]; R.append(h/np.linalg.norm(h,axis=0))
    R=np.array(R); rest=np.array([rest[i] for i in range(m.n_parts)]); A=R; t=X-np.einsum('nij,nj->ni',R,rest)
    out=[]
    for P,N,UV,T,k,w in soup(E,ents,pal=pal):
        W=np.zeros((len(w),m.n_parts))
        for i,d in enumerate(w):
            for q,v in d.items():
                if q<m.n_parts: W[i,q]=v
        W/=np.maximum(W.sum(1,keepdims=True),1e-9)
        M=np.einsum('in,njk->ijk',W,A); tt=W@t; p=P.reshape(-1,3); n=N.reshape(-1,3)
        out.append(((np.einsum('ijk,ik->ij',M,p)+tt).reshape(P.shape),np.einsum('ijk,ik->ij',M,n).reshape(N.shape),UV,T,k,w))
    return out,X
def poses(p,out,keys,pal=PAL,ents=(0,2,4,5,6),yaws=(.5,-1.2,3.6),size=(420,460),h=1000):
    a,E=load(p); mv=moves(); rows=[]
    for k,f in keys:
        s,X=posed(E,ents,mv[k],f,pal); c=X[2]; r0=-np.arctan2(1,0)*0
        r=[draw(s,y,at=c+np.array([0,-40,0]),h=h,size=size) for y in yaws]; ImageDraw.Draw(r[0]).text((5,5),'%x/%d'%(k,f),fill=(255,255,0)); rows.append(np.hstack([np.array(i) for i in r]))
    n=(len(rows)+1)//2; 
    if len(rows)%2: rows.append(rows[-1]*0)
    Image.fromarray(np.hstack([np.vstack(rows[:n]),np.vstack(rows[n:])])).save(out)
if __name__=='__main__':
    mv=moves(); print(len(mv),{hex(k):fcv.parse(v).max_frame if hasattr(fcv.parse(v),'max_frame') else len(v) for k,v in list(mv.items())})
