import sys; sys.path[:0]=['/tmp/hb','/tmp/rj/w']
from pose import *; import vi
rows,en=vi.items(sys.argv[1]); mv=moves()
wa=U.Archive(open('/tmp/pcw/PC Weapons/em/wep07.drs','rb').read(),'>'); wm=vi.soupm(wa.entry(1),wa.entry(2))
def posem(E,b,t,data,f):
    F=list(E); F[6]=b; F[13]=t  # any model on Leon's skeleton
    s=vi.soupm(b,t); m=modelbin.parse(E[0]); _,rest=RP.fk(m,({},np.array(m.parts[0].pos))); fr=evalhost.Player(m,fcv.parse(data),ik=False).frame(f); X=np.array(fr.world,float)
    R=np.array([(lambda h:h/np.linalg.norm(h,axis=0))(np.array(fr.mat[i]).reshape(3,4)[:,:3]) for i in range(m.n_parts)]); rest=np.array([rest[i] for i in range(m.n_parts)]); tt=X-np.einsum('nij,nj->ni',R,rest); o=[]
    for P,N,UV,T,k,w in s:
        W=np.zeros((len(w),m.n_parts)); 
        for i,d in enumerate(w):
            for q,v in d.items(): W[i,q]=v
        W/=W.sum(1,keepdims=True); M=np.einsum('in,njk->ijk',W,R); q=W@tt; o.append(((np.einsum('ijk,ik->ij',M,P.reshape(-1,3))+q).reshape(P.shape),np.einsum('ijk,ik->ij',M,N.reshape(-1,3)).reshape(N.shape),UV,T,k,w))
    return o,R,X
def weapon(R,X,zb):
    A=np.concatenate([q[0].reshape(-1,3) for q in wm]); c=(A.min(0)+A.max(0))/2; a=np.pi-np.radians(45); ca,sa=np.cos(a),np.sin(a); s=1.; fy=np.percentile(s*A[:,1],85); q=(c[0],-s*c[2]); pos=np.array([-(q[0]*ca-q[1]*sa),10-(q[0]*sa+q[1]*ca),(zb+13.4+5)-fy])
    Rx=np.array([[1,0,0],[0,0,-s],[0,s,0]]); Rz=np.array([[ca,-sa,0],[sa,ca,0],[0,0,1]]); M=Rz@Rx; return [((P@M.T+pos)@R[2].T+X[2],(N@M.T)@R[2].T,UV,T,k,w) for P,N,UV,T,k,w in wm]
out=[]
for cost,p,zb in ((0,'/tmp/rj/c/em/pl00.drs',-165),(1,'/tmp/rj/c/em/pl08.drs',-140),(2,'/tmp/rq/v2.drs',-140)):
    a,E=load(p); r=[x for x in rows if x[1]==3 and x[2]==cost][0]; l=[]
    for (k,f,y,w,ptc) in ((0x86,20,2.7,1,.1),(0x86,20,-.3,0,0),(0x82,24,-2.2,1,.1),(0x94,5,.9,1,0),(0xf4,20,2.2,1,.3)):
        s,X=posed(E,(0,2,4,5,6),mv[k],f); b,R,XX=posem(E,en[r[3]],en[r[4]],mv[k],f); s=s+b+(weapon(R,XX,zb) if w else [])
        l.append(np.array(draw(s,y,at=X[2]+np.array([0,-40,0]),h=900,size=(440,500),pitch=ptc)))
    out.append(np.hstack(l))
Image.fromarray(np.vstack(out)).save('/tmp/hb/bpv.png')
