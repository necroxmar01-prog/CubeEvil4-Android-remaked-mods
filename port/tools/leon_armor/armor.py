"""Tactical armour after DevJunior's picture (130501), fitted to Leon's body (pl08 v65), as the vest costume."""
from rd import *
import skin_head_fbx as HF, skin_hair_fbx as H, skin_slim as S
from scipy.spatial import cKDTree, ConvexHull
from PIL import Image
src,out=sys.argv[1:]
a,E=load(src); body=E[0]; HARN={14,15}
bc=B.model_corners(body)
BT=np.concatenate([c[1] for c in bc if body[c[0]+0xC] in (5,6)]).astype(float); BT=BT[(BT[...,1].min(1)>1000)]
bp=np.concatenate([c[1].reshape(-1,3) for c in bc if body[c[0]+0xC] in (5,6)]).astype(float); bw=[w for c in bc if body[c[0]+0xC] in (5,6) for w in c[4]]
_,ui=np.unique(np.round(bp,1),axis=0,return_index=True); bp=bp[ui]; bw=[bw[i] for i in ui]; tree=cKDTree(bp)
v0=BT[:,0]; e1=BT[:,1]-v0; e2=BT[:,2]-v0
def ray(o,d):
    """outermost hit distance"""
    h=np.cross(d,e2); det=(e1*h).sum(1); ok=np.abs(det)>1e-9; f=np.where(ok,1/np.where(ok,det,1),0); s=o-v0; u=f*(s*h).sum(1); q=np.cross(s,e1); v=f*(q@d); t=f*(e2*q).sum(1)
    m=ok&(u>=-1e-4)&(v>=-1e-4)&(u+v<=1.0001)&(t>0); return t[m].max() if m.any() else np.nan
def hull_r(ang,r):
    """polar profile -> its convex hull (cloth pulled taut)"""
    g=np.isfinite(r); p=np.c_[np.cos(ang[g])*r[g],np.sin(ang[g])*r[g]]; h=p[ConvexHull(p).vertices]; h2=np.roll(h,-1,0); o=[]
    for t in ang:
        d=np.array([np.cos(t),np.sin(t)]); den=d[0]*(h2-h)[:,1]-d[1]*(h2-h)[:,0]; 
        with np.errstate(all='ignore'): s=(h[:,0]*(h2-h)[:,1]-h[:,1]*(h2-h)[:,0])/den; k=(h[:,0]*d[1]-h[:,1]*d[0])/den
        m=(k>=-1e-6)&(k<=1.000001)&(s>0); o.append(s[m].max() if m.any() else np.nan)
    return np.array(o)
TH=np.radians(np.arange(0,360,4)); YS=np.arange(1165,1345,10.); ZC=0.
HR=np.array([hull_r(TH,np.array([ray(np.array([0,y,ZC]),np.array([np.sin(t),0,np.cos(t)])) for t in TH])) for y in YS])
from scipy.ndimage import gaussian_filter1d, map_coordinates
HR=gaussian_filter1d(HR,1.2,axis=0,mode='nearest')
def torso(th,y,off):
    th=np.asarray(th,float); y=np.asarray(y,float); r=map_coordinates(np.c_[HR,HR[:,:1]],np.broadcast_arrays(np.atleast_1d(np.clip((y-1165)/10,0,len(YS)-1)),np.atleast_1d((np.degrees(th)%360)/4)),order=1).reshape(np.broadcast(th,y).shape)+off
    return np.stack([np.sin(th)*r,np.broadcast_to(y,r.shape),ZC+np.cos(th)*r],-1)
RECT=dict(strap=(0,0,1024,150),carbon=(0,160,480,400),panel=(490,160,400,400),web=(0,570,512,60),red=(0,640,512,60),yoke=(0,710,512,200),rplast=(900,160,124,120),metal=(900,290,124,120),dark=(900,420,124,120),mag=(520,570,240,330),loop=(770,570,250,330))
def uvr(name,u,v):
    x,y,w,h=RECT[name]; return np.stack([(x+3+np.asarray(u)*(w-6))/1024,1-(y+3+np.asarray(v)*(h-6))/1024],-1)
PCS=[]  # tris(n,3,3), uv(n,3,2), weights mode
def add(T,UV,mode): PCS.append((np.asarray(T,float),np.asarray(UV,float),mode))
def grid(Pg,uv,mode,rim=None,rimuv='dark',flip=False):
    """a surface grid (rows, cols, 3) drawn outwards, with a rim down to the grid `rim`"""
    T=[];U=[]; n,m=Pg.shape[:2]
    def q(p,t): 
        i=(0,1,2,0,2,3) if not flip else (0,2,1,0,3,2)
        T.extend([[p[i[0]],p[i[1]],p[i[2]]],[p[i[3]],p[i[4]],p[i[5]]]]); U.extend([[t[i[0]],t[i[1]],t[i[2]]],[t[i[3]],t[i[4]],t[i[5]]]])
    for i in range(n-1):
        for j in range(m-1): q((Pg[i,j],Pg[i+1,j],Pg[i+1,j+1],Pg[i,j+1]),(uv[i,j],uv[i+1,j],uv[i+1,j+1],uv[i,j+1]))
    if rim is not None:
        loop=[(0,j) for j in range(m-1)]+[(i,m-1) for i in range(n-1)]+[(n-1,j) for j in range(m-1,0,-1)]+[(i,0) for i in range(n-1,0,-1)]
        du=uvr(rimuv,[.3,.3,.7,.7],[.3,.7,.7,.3])
        for k,(i,j) in enumerate(loop):
            i2,j2=loop[(k+1)%len(loop)]; q((Pg[i,j],Pg[i2,j2],rim[i2,j2],rim[i,j]),du)
    add(T,U,mode)
def ping(name,L,scale,v0=0,v1=1):
    pass
def ribbon(L0,L1,tex,mode,rep=1,off=None,flip=False,rimuv='dark'):
    """a band between two edge curves (n,3); off: rim curves underneath; the texture runs back and forth `rep` times"""
    n=len(L0); s=np.r_[0,np.cumsum(np.linalg.norm(np.diff((L0+L1)/2,axis=0),axis=1))]; s/=s[-1]
    # breaks of the texture fall on grid lines
    x=s*rep; u=np.abs((x+1)%2-1); u=1-np.abs(1-(x%2)); g=np.stack([L0,(L0+L1)/2,L1],1); uv=np.stack([uvr(tex,u,np.full(n,v)) for v in(0,.5,1)],1)
    rim=None if off is None else np.stack([off[0],(off[0]+off[1])/2,off[1]],1)
    grid(g,uv,mode,rim,rimuv,flip)
def box(c,ax,size,tex,mode,taper=1.,uvface=None):
    """box at c, axes (right, up, out), size (w,h,d); front face with a small bevel"""
    r,u,o=[np.asarray(x,float)/np.linalg.norm(x) for x in ax]; w,h,d=np.array(size)/2; b=min(w,h,d)*.45
    f=lambda sx,sy,z,k=0: c+r*sx*(w-k)+u*sy*(h-k)+o*z
    ring=[(-1,-1),(1,-1),(1,1),(-1,1)]; T=[];U=[]
    t=lambda sx,sy: uvr(tex,.5+.5*sx*.98,.5-.5*sy*.98)
    F=[f(x,y,d,b) for x,y in ring]; M=[f(x,y,d-b) for x,y in ring]; Bk=[f(x,y,-d) for x,y in ring]; tt=[t(*p) for p in ring]
    def q(a,b_,c_,d_,ua,ub,uc,ud): T.extend([[a,b_,c_],[a,c_,d_]]); U.extend([[ua,ub,uc],[ua,uc,ud]])
    q(*F,*tt)
    for i in range(4):
        j=(i+1)%4; q(M[i],M[j],F[j],F[i],tt[i],tt[j],tt[j],tt[i])
        k=.12; e=lambda p,s_: uvr(tex,.5+.5*p[0]*(1-s_),.5-.5*p[1]*(1-s_)); q(Bk[i],Bk[j],M[j],M[i],e(ring[i],k),e(ring[j],k),tt[j],tt[i])
    add(T,U,mode)
def cyl(c,axis,up,r,L,tex,mode,n=10):
    x=axis/np.linalg.norm(axis); u=up-x*(up@x); u/=np.linalg.norm(u); w=np.cross(x,u); T=[];U=[]
    ang=np.linspace(0,2*np.pi,n+1); ring=[u*np.cos(t)*r+w*np.sin(t)*r for t in ang]; t4=uvr(tex,[.2,.2,.8,.8],[.2,.8,.8,.2])
    for i in range(n):
        A,B_=c-x*L/2+ring[i],c-x*L/2+ring[i+1]; C_,D=c+x*L/2+ring[i+1],c+x*L/2+ring[i]
        T+= [[A,C_,B_],[A,D,C_]]; U+=[[t4[0],t4[2],t4[1]],[t4[0],t4[3],t4[2]]]; ce=c+x*L/2; cs=c-x*L/2
        T+=[[ce,C_,D],[cs,A,B_]]; U+=[[t4[0]]*3]*2
    add(T,U,mode)
def frame_at(P,out):
    o=out/np.linalg.norm(out); u=np.array([0,1.,0]); u-=o*(u@o); u/=np.linalg.norm(u); return np.cross(u,o),u,o
def on_torso(deg,y,off):
    t=np.radians(deg); P=torso(t,y,off); A,B_=torso(t+.06,y,off),torso(t-.06,y,off); C_,D=torso(t,y+10,off),torso(t,y-10,off)
    n=np.cross(A-B_,C_-D); n=n/np.linalg.norm(n); return P,frame_at(P,n if n@np.array([np.sin(t),0,np.cos(t)])>0 else -n)
# belts
for y in (1278.,1212.):
    t=np.radians(np.linspace(0,360,73)); hi,lo=torso(t,np.full(73,y+13),6),torso(t,np.full(73,y-13),6); hi2,lo2=torso(t,np.full(73,y+13),0),torso(t,np.full(73,y-13),0)
    ribbon(hi,lo,'web','cloth',12,(hi2,lo2),flip=True)
    P,F=on_torso(11,y,10); box(P,F,(44,34,12),'metal','rigid'); box(P-F[0]*4+F[2]*4,F,(20,18,10),'dark','rigid')
    P,F=on_torso(-3,y,9)
    for s in(-1,1): box(P+F[0]*s*13,F,(6,36,9),'metal','rigid'); box(P+F[1]*s*15,F,(26,6,9),'metal','rigid')
    P,F=on_torso(-15,y,9); box(P,F,(30,31,8),'web','rigid')
# panels
def panel(d0,d1,top,bot,tex='panel',off=13,mirror=False,n=17,m=9):
    u=np.linspace(0,1,n); th=np.radians(d0+(d1-d0)*u); tp=np.interp(u,*zip(*top)); bt=np.interp(u,*zip(*bot)); v=np.linspace(0,1,m)
    Y=tp[:,None]*(1-v)+bt[:,None]*v; TT=np.repeat(th[:,None],m,1); hi,lo=max(tp),min(bt)
    uv=uvr(tex,np.repeat((1-u if mirror else u)[:,None],m,1),(hi-Y)/(hi-lo)); grid(torso(TT,Y,off),uv,'stiff',torso(TT,Y,1),'dark',flip=not(d1<d0))
TOP=[(0,1300),(.12,1306),(.24,1308),(.32,1332),(.62,1332),(.72,1308),(1,1306)]; BOT=[(0,1200),(.1,1190),(.2,1188),(.28,1166),(.58,1166),(.7,1188),(1,1192)]
panel(-24,-84,TOP,BOT); panel(24,84,TOP,BOT)
RT=[(0,1300),(.3,1322),(.7,1322),(1,1300)]; RB=[(0,1192),(1,1192)]
panel(118,158,RT,RB,n=11); panel(-118,-158,RT,RB,n=11)
# magazines on his right side, shell loops on the right panel
for d in (-94,-109):
    P,F=on_torso(d,1246,25); box(P,F,(42,128,26),'mag','rigid'); box(P+F[1]*62,F,(32,26,18),'metal','rigid'); box(P+F[1]*72,F,(24,12,12),'dark','rigid')
P,F=on_torso(-51,1250,16); box(P,F,(40,112,5),'loop','rigid')
for k in range(5):
    Q=P+F[1]*(42-k*20); cyl(Q+F[2]*6,F[0],F[1],8.5,34,'loop','rigid'); cyl(Q+F[2]*6,F[0],F[1],7,46,'rplast','rigid')
# shoulder straps: slices of the torso at constant x, pulled taut
PH=np.radians(np.arange(-90,271,3)); CY,CZ=1430.,-20.
SL={}
def slice_(x):
    if x not in SL:
        r=np.array([ray(np.array([x,CY,CZ]),np.array([0,np.sin(p),np.cos(p)])) for p in PH]); SL[x]=hull_r(PH[:-1],np.minimum(r[:-1],330)); SL[x]=np.r_[SL[x],SL[x][0]]
    return SL[x]
XS=np.arange(64,150,4.)
SR={s:gaussian_filter1d(np.array([slice_(s*x) for x in XS]),1.0,axis=0,mode='nearest') for s in(-1,1)}
def sh(s,x,ph,off):
    r=map_coordinates(SR[s],[np.clip((np.asarray(x)-64)/4,0,len(XS)-1),(np.degrees(ph)+90)/3],order=1)+off
    return np.stack([np.broadcast_to(s*np.asarray(x,float),np.shape(ph)),CY+np.sin(ph)*r,CZ+np.cos(ph)*r],-1)
fine=np.radians(np.arange(-80,262,1.))
def cut(s,x,y0,y1,n):
    """angles from height y0 (front) over the shoulder to y1 (back), n of them evenly along the way"""
    p=sh(s,np.full(len(fine),float(x)),fine,0); top=p[:,1].argmax(); i0=np.where(p[:top,1]>=y0)[0][0]; i1=top+np.where(p[top:,1]>=y1)[0][-1]
    L=np.r_[0,np.cumsum(np.linalg.norm(np.diff(p[i0:i1+1],axis=0),axis=1))]; return np.interp(np.linspace(0,L[-1],n),L,fine[i0:i1+1]),p[top,1]
def seg(s,x,ya,yb,back,n):
    p=sh(s,np.full(len(fine),float(x)),fine,0); top=p[:,1].argmax(); r=slice(top,None) if back else slice(0,top); y=p[r,1]; f=fine[r]; o=np.argsort(y); return np.interp(np.linspace(ya,yb,n),y[o],f[o])
def band(s,xc,w,ph,off,thick,tex,rep=1):
    xc=np.broadcast_to(xc,ph.shape); w=np.broadcast_to(w,ph.shape); f=(s<0)
    # stiff across: both edges and the middle clear the body
    e=[sh(s,xc-w/2,ph,off),sh(s,xc,ph,off+2),sh(s,xc+w/2,ph,off)]; b=[sh(s,xc-w/2,ph,0),sh(s,xc,ph,0),sh(s,xc+w/2,ph,0)]
    n=len(ph); q=(e[0]+e[2])/2; l=np.r_[0,np.cumsum(np.linalg.norm(np.diff(q,axis=0),axis=1))]; l/=l[-1]; x=l*rep; u=1-np.abs(1-(x%2)); uv=np.stack([uvr(tex,u,np.full(n,v)) for v in(0,.5,1)],1)
    grid(np.stack(e,1),uv,'cloth',np.stack(b,1),'dark',flip=not f); return e
for s in(-1,1):
    ph,top=cut(s,104,1385,1478,41); u=np.linspace(0,1,41)
    w=np.interp(u,[0,.03,.5,.68,.8,.94,1],[46,54,58,66,76,72,44]); xc=np.interp(u,[0,.3,.55,1],[104,108,106,100])
    band(s,xc,w,ph,12,12,'strap')
    band(s,104,32,seg(s,104,1318,1392,False,9),8,8,'web'); band(s,100,32,seg(s,100,1484,1300,True,17),7,7,'web',2)
    def at(x,y,back,off): 
        p=seg(s,x,y,y,back,1); P=sh(s,np.array([float(x)]),p,off)[0]; q=sh(s,np.array([float(x)]*2),np.array([p[0]-.05,p[0]+.05]),off); d=q[1]-q[0]; o=np.cross(d,[1.,0,0]); o=o if (o@(P-np.array([P[0],CY,CZ])))>0 else -o; return P,frame_at(P,o)
    P,F=at(104,1356,False,13); box(P+F[1]*13,F,(48,22,15),'rplast','rigid'); box(P-F[1]*13,F,(48,22,15),'rplast','rigid'); box(P,F,(36,14,13),'rplast','rigid')
    P,F=at(104,1386,False,11); box(P,F,(42,9,11),'metal','rigid')
    for y in(1462,1330): P,F=at(100,y,True,11); box(P,F,(44,20,11),'dark','rigid'); box(P+F[2]*3,F,(32,7,10),'metal','rigid')
    # red band over the strap at the top of the shoulder
    i=int(np.argmin(np.abs(u-.42))); band(s,106,70,np.linspace(ph[i-2],ph[i+1],5),17,5,'red')
    # shoulder shell: along the arm (x), around it (angle from up, + to the front)
    AY,AZ=1508.,-34.; sa=np.linspace(186,352,15); al=np.linspace(-1,1,17)
    half=np.radians(np.interp(sa,[186,205,250,300,335,352],[38,58,84,74,52,34])); mid=np.radians(np.interp(sa,[186,260,352],[0,2,6]))
    prof=[]
    for x in sa:
        r=[ray(np.array([s*x,AY,AZ]),np.array([0,np.cos(t),np.sin(t)])) for t in np.radians(np.arange(-90,91,10))]; prof.append(np.nanmax([min(v,125) for v in r if np.isfinite(v)]))
    prof=gaussian_filter1d(np.array(prof),2.0,mode='nearest'); print('arm radius',s,np.round(prof))
    bul=12+13*np.sin(np.linspace(0,np.pi,15))
    def shell(off):
        g=np.zeros((15,17,3))
        for i,x in enumerate(sa):
            t=mid[i]+half[i]*al; r=prof[i]+bul[i]+off; g[i]=np.stack([np.full(17,s*x),AY+np.cos(t)*r,AZ+np.sin(t)*r],1)
        return g
    uv=uvr('carbon',np.repeat((.5+.5*al)[None],15,0),np.repeat(np.linspace(0,1,15)[:,None],17,1)); O,I=shell(0),shell(-7)
    grid(O,uv,'arm%d'%s,I,'dark',flip=s>0); grid(I,uvr('dark',np.full((15,17),.5),np.full((15,17),.5)),'arm%d'%s,flip=s<0)
    # raised edge plate at the front with rivets
    def pt(x,t,off):
        r=np.interp(x,sa,prof+bul)+off; return np.array([s*x,AY+np.cos(t)*r,AZ+np.sin(t)*r])
    ed=[(x,np.interp(x,sa,mid+half)) for x in np.linspace(200,335,13)]
    o0=np.array([pt(x,t+.01,5) for x,t in ed]); o1=np.array([pt(x,t-.30,5) for x,t in ed]); b0=np.array([pt(x,t+.01,-3) for x,t in ed]); b1=np.array([pt(x,t-.30,-1) for x,t in ed])
    ribbon(o0,o1,'dark','arm%d'%s,1,(b0,b1),flip=s<0)
    for x in(222,268,312):
        t=np.interp(x,sa,mid+half)-.15; P=pt(x,t,5); o=np.array([0,np.cos(t),np.sin(t)]); cyl(P,o,np.array([1.,0,0]),6.5,6,'metal','arm%d'%s,8)
    # red strap round the arm, over the shell's lower end
    t=np.radians(np.linspace(0,360,37)); rr_=[]
    for q in t:
        rs=[ray(np.array([s*x,AY,AZ]),np.array([0,np.cos(q),np.sin(q)])) for x in(312,326)]; rs=[v for v in rs if np.isfinite(v) and v<130]; b=max(rs) if rs else 70
        d=np.abs((q+np.pi)%(2*np.pi)-np.pi); on=d<np.radians(62); rr_.append((np.interp(319,sa,prof+bul)+5) if on else b+5)
    rr_=np.array(rr_); rr_=np.maximum(rr_,gaussian_filter1d(rr_,1.3,mode='wrap')); rr_[-1]=rr_[0]
    ring=lambda x,o: np.stack([np.full(37,s*x),AY+np.cos(t)*(rr_+o),AZ+np.sin(t)*(rr_+o)],1)
    ribbon(ring(306,0),ring(332,0),'red','arm%d'%s,4,(ring(306,-5),ring(332,-5)),flip=s<0)
    P=pt(319,.35,9); o=np.array([0,np.cos(.35),np.sin(.35)]); r=np.array([s*1.,0,0]); box(P,(np.cross(r,o),r,o),(40,34,8),'rplast','arm%d'%s) if s>0 else box(P,(np.cross(r,o),r,o),(40,34,8),'rplast','arm%d'%s)
    # the shell hangs from the shoulder strap
    x=np.linspace(128,206,9); z=np.array([-44.,-14.]); top_=lambda xx,zz: 1300+ray(np.array([s*xx,1300.,zz]),np.array([0,1.,0]))
    h=np.array([max(top_(xx,z[0]),top_(xx,z[1])) for xx in x]); h=np.maximum(np.where(x<190,h+3,0),np.interp(x,[128,186,206],[h[0]+3,AY+prof[0]+3,AY+np.interp(206,sa,prof+bul)-9])); 
    e=[np.stack([s*x,h,np.full(9,q)],1) for q in z]; d=[k-np.array([0,6,0]) for k in e]; ribbon(e[0],e[1],'web','cloth',1,tuple(d),flip=s>0)
# yoke's bar across the back
xs=np.linspace(-84,84,17); yb=np.array([1548.,1534,1520,1506]); zz=np.array([[-ray(np.array([x,y,0.]),np.array([0,0,-1.])) for y in yb] for x in xs]); zz=np.minimum(zz.min(0)[None]*.55+zz*.45,zz)
Pb=np.stack([np.repeat(xs[:,None],4,1),np.repeat(yb[None],17,0),zz-8],-1); wd=np.interp(np.abs(xs),[0,50,84],[.8,.85,1.5]); Pb[...,1]=1527+(Pb[...,1]-1527)*wd[:,None]
uvb=uvr('yoke',np.repeat(np.linspace(0,1,17)[:,None],4,1),np.repeat(np.linspace(0,1,4)[None],17,0)); grid(Pb,uvb,'cloth',Pb+np.array([0,0,10.]),'dark',flip=False)
# ---- weights, normals, model
def knn(P,k,sig):
    d,j=tree.query(P,k=k); W=np.exp(-(d-d[:,:1])/sig); o=[]
    for i in range(len(P)):
        a_={}
        for q,v in zip(j[i],W[i]):
            tot=sum(bw[q].values())
            for b,x in bw[q].items(): a_[b]=a_.get(b,0)+v*x/tot
        o.append(a_)
    return o
def norm(w,k=3):
    t=sorted(w.items(),key=lambda x:-x[1])[:k]; z=sum(v for _,v in t); return {b:v/z for b,v in t if v/z>.03}
Ps,Ns,Us,Ws=[],[],[],[]
for T,U_,mode in PCS:
    fn=np.cross(T[:,1]-T[:,0],T[:,2]-T[:,0]); A=np.linalg.norm(fn,axis=1); ok=A>1e-3; T,U_,fn=T[ok],U_[ok],fn[ok]/A[ok][:,None]; A=A[ok]
    key=np.round(T.reshape(-1,3),1); uq,inv=np.unique(key,axis=0,return_inverse=True); inv=inv.reshape(-1); by=[[] for _ in uq]
    for c_,i in enumerate(inv): by[i].append(c_//3)
    N=np.zeros((len(T)*3,3))
    for c_,i in enumerate(inv):
        f=fn[c_//3]; n=sum(fn[q]*A[q] for q in by[i] if fn[q]@f>.6); N[c_]=n/np.linalg.norm(n)
    if mode=='rigid': w=norm(knn(uq.mean(0)[None],40,25)[0]); wu=[w]*len(uq)
    elif mode.startswith('arm'):
        s=int(mode[3:]); m=(bp[:,0]*s>215)&(bp[:,0]*s<330); acc={}
        for i in np.where(m)[0]:
            for b,v in bw[i].items(): acc[b]=acc.get(b,0)+v
        w=norm(acc,2); wu=[w]*len(uq)
    else: wu=[norm(x) for x in knn(uq,*((60,30) if mode=='stiff' else (14,10)))]
    Ps.append(T.reshape(-1,3)); Ns.append(N); Us.append(U_.reshape(-1,2)); Ws+= [wu[i] for i in inv]
AP=np.concatenate(Ps); print('armour triangles',len(AP)//3,'arm weights',w)
# palette: the atlas in the harness' place, its second picture dropped
imgs=G.tpl_images(E[1])
import copy
h=bytearray(imgs[14][0]); struct.pack_into('>HH',h,0,1024,1024); im=Image.open('atlas.png').convert('RGBA'); r=G.encode_image(im,bytes(h)); print(type(r), (len(r[1]) if isinstance(r,tuple) else len(r))); imgs[14]=r if isinstance(r,tuple) else (bytes(h),r)
imgs[15]=G.encode_image(Image.new('RGBA',(8,8),(30,30,32,255)),bytes(imgs[15][0]))
E[1]=G.build_tpl(imgs)
hdr=None; P_,N_,U_,W_,parts=[],[],[],[],[]; o=0
for p,Pc,Nc,UVc,wc in bc:
    t=body[p+0xC]
    if t in HARN: hdr=body[p:p+0x18] if t==14 else hdr; continue
    n=len(Pc)*3; P_.append(Pc.reshape(-1,3)); N_.append(Nc.reshape(-1,3)); U_.append(UVc.reshape(-1,2)); W_+=wc; i=np.arange(o,o+n).reshape(-1,3); o+=n; parts.append((bytes(body[p:p+0x18]),np.stack([i]*3,2)))
n=len(AP); P_.append(AP); N_.append(np.concatenate(Ns)); U_.append(np.concatenate(Us)); W_+=Ws; i=np.arange(o,o+n).reshape(-1,3); parts.append((bytes(hdr),np.stack([i]*3,2)))
P_,N_,U_=map(np.concatenate,(P_,N_,U_)); model=HF.build_model(body,P_,N_,U_,parts)
per=[]
for wd in W_:
    t=sorted(wd.items(),key=lambda x:-x[1])[:3]; z=sum(v for _,v in t); per.append(tuple((b,100.*v/z) for b,v in t))
order=B.model_positions_order(P_,model); print('weights',H.write_weights(model,[per[i] for i in order])[:2]); E[0]=bytes(model)
bb=U.build_body(E,a.types); open(out,'wb').write(U.build_archive(a,bb)); print('data',len(bb))
