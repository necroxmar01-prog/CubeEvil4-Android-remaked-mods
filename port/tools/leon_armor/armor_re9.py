"""The vest costume after RE9's Leon: his tactical harness, holster and shell loops on our Leon, shoulder pads modelled after the picture."""
import sys
src_txt=open('armor.py').read(); exec(src_txt.split('# belts\n')[0])
import re9_vest as rq
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
RECT.clear(); RECT.update(olive=(0,450,118,60),yellow=(130,450,116,60),knit=(258,450,252,60),pad=(0,0,384,384),web=(0,392,512,48),dark=(396,6,110,108),metal=(396,134,110,110),brass=(396,264,110,112))
def uvr(name,u,v):
    x,y,w,h=RECT[name]; return np.stack([(x+2+np.asarray(u)*(w-4))/512,1-(y+2+np.asarray(v)*(h-4))/512],-1)
KEYS=[]; _add=add
def add(T,UV,mode): PCS.append((np.asarray(T,float),np.asarray(UV,float),mode)); KEYS.append(('pad',None))
# --- the harness from RE9's body onto ours
def caster(T):
    v0,e1,e2=T[:,0],T[:,1]-T[:,0],T[:,2]-T[:,0]
    def f(o,d):
        h=np.cross(d,e2); det=(e1*h).sum(1); ok=np.abs(det)>1e-9; q=np.where(ok,1/np.where(ok,det,1),0); s=o-v0; u=q*(s*h).sum(1); c=np.cross(s,e1); v=q*(c@d); t=q*(e2*c).sum(1)
        m=ok&(u>=-1e-4)&(v>=-1e-4)&(u+v<=1.0001)&(t>0); return t[m].max() if m.any() else np.nan
    return f
Ps_,_,_,tr=rq.piece('Set00_Inner_Cloth1_Mat'); ST=Ps_[tr[:,:,0]]; ST=ST[np.abs(ST[...,0]).max(1)<235]
DT=BT[np.abs(BT[...,0]).max(1)<235]; fs,fd=caster(ST),caster(DT)
vest=[(n,)+rq.piece(n) for n in rq.GR['vest']]; allv=np.concatenate([v[1] for v in vest])
uq,inv=np.unique(np.round(allv,1),axis=0,return_inverse=True); inv=inv.reshape(-1)
k=np.interp(uq[:,1],[1360,1470],[0,.8]); O=np.stack([uq[:,0]*k,np.minimum(uq[:,1],1440),np.full(len(uq),-15.)],1); D=uq-O; r=np.linalg.norm(D,axis=1); D/=r[:,None]
rs=np.array([fs(o,d) for o,d in zip(O,D)]); rd_=np.array([fd(o,d) for o,d in zip(O,D)])
bad=~(np.isfinite(rs)&np.isfinite(rd_)); delta=np.where(bad,0,rd_-np.where(bad,0,rs)); t3=cKDTree(uq)
if bad.any(): gi=np.where(~bad)[0]; delta[bad]=delta[gi[cKDTree(uq[gi]).query(uq[bad])[1]]]
nb=t3.query_ball_point(uq,45.); delta=np.array([np.median(delta[i]) for i in nb]); delta=np.array([delta[i].mean() for i in nb])
print('harness: vertices',len(uq),'moved out by %.0f..%.0f, median %.0f'%(delta.min(),delta.max(),np.median(delta)),'no ray',bad.sum())
ff=caster(BT); rf=np.array([ff(o,d) if abs(q[0])<215 else np.nan for o,d,q in zip(O,D,uq)]); rf=np.where(rf>r+delta+45,np.nan,rf)
need=np.where(~np.isfinite(rf),0,np.maximum(0,np.where(np.isfinite(rf),rf,0)+4.0-(r+delta))); nb2=t3.query_ball_point(uq,22.); need=np.minimum(need,40); push=np.array([need[i].max() for i in nb2]); push=np.maximum(np.array([push[i].mean() for i in nb2]),need); print('pushed clear',(need>0).sum(),'most %.0f'%need.max())
NU=uq+D*(delta+push)[:,None]; o=0
def comps(P,tri):
    _,w=np.unique(np.round(P/.2),axis=0,return_inverse=True); w=w.reshape(-1); f=w[tri]; n=w.max()+1
    g=coo_matrix((np.ones(len(f)*2),(np.r_[f[:,0],f[:,1]],np.r_[f[:,1],f[:,2]])),shape=(n,n)); return connected_components(g,directed=False)[1][f[:,0]]
def put(P,T,tr,key):
    c=comps(P,tr[:,:,0])
    for i in np.unique(c):
        m=c==i; q=P[tr[m][:,:,0]]; size=np.ptp(q.reshape(-1,3),axis=0).max(); PCS.append((q,T[tr[m][:,:,2]],'rigid' if size<62 else ('stiff' if q[...,1].max()<1335 and size>110 else 'cloth'))); KEYS.append((key,None))
for n,P,N,T,tr in vest: put(NU[inv[o:o+len(P)]],T,tr,'vest'); o+=len(P)
SL_={'Set00_RequiemHolster_Body_Mat':1900,'Set00_RequiemHolster_Metal_Mat':1500,'Set00_BH_Cloth_Mat':1500,'Set00_RequiemBullet_Mat':260}
def slim(n):
    P,N,T,tr=rq.piece(n)
    if n not in SL_: return P,N,T,tr
    V,VN,WT,F,_,_=B.reduce(P,tr,T,SL_[n]); return V,VN,WT.reshape(-1,2),np.stack([F,F,np.arange(len(F)*3).reshape(-1,3)],2)
def carried(names,key,extra=0):
    ps=[slim(n) for n in names]; A=np.concatenate([p[0] for p in ps]); d,j=t3.query(A); w=np.exp(-d/15); mvv=((NU-uq)[j]*w[:,None]).sum(0)/w.sum(); c=A.mean(0)
    if extra: q=np.array([c[0],0,c[2]]); mvv=mvv+q/np.linalg.norm(q)*extra
    print(key,'moved',np.round(mvv)); return ps,mvv
hw=None
for names,key in ((rq.GR['prop'][:3],'prop'),):
    ps,mvv=carried(names,key)
    for (P,N,T,tr),nm in zip(ps,names):
        if 'Holster_Metal' in nm: co=comps(P,tr[:,:,0]); big=np.array([np.ptp(P[tr[co==i][:,:,0]].reshape(-1,3),axis=0).max()>25 for i in range(co.max()+1)]) if len(tr) else []; PCS.append((P[tr[:,:,0]]+mvv,np.where(big[co][:,None,None],uvr('dark',[.3,.7,.5],[.3,.3,.7]),uvr('metal',[.3,.7,.5],[.3,.3,.7])),'at_'+key)); KEYS.append(('pad',None)); continue
        PCS.append((P[tr[:,:,0]]+mvv,T[tr[:,:,2]],'at_'+key)); KEYS.append((key,None))
# five rounds in the loops (the model has one)
P,N,T,tr=slim('Set00_RequiemBullet_Mat'); bh=rq.piece('Set00_BH_Cloth_Mat')[0]; y0=P[:,1].mean(); ytop=bh[:,1].max()-9
ps=np.linspace(0,ytop-y0,5); up=np.array([0,1.,0]); 
fx=[np.polyfit(bh[:,1],bh[:,c_],1)[0] for c_ in(0,2)]; hy=[np.array([fx[0]*q,q,fx[1]*q]) for q in ps]; print('loops lean',np.round(fx,2))
for q,h_ in zip(ps,hy):
    sh_=h_-hy[0]; sh_[1]=q; X=P[tr[:,:,0]]+mvv+sh_; ax=np.linalg.svd(P-P.mean(0),full_matrices=False)[2][0]; al=(P[tr[:,:,0]]-P.mean(0))@ax; al=al.mean(1); al=(al-al.min())/np.ptp(al)
    tip=al>.62 if ax[2]>0 else al<.38; uvm=uvr('metal',[.3,.7,.5],[.3,.3,.7]); uvb=uvr('brass',[.3,.7,.5],[.3,.3,.7]); PCS.append((X,np.where(tip[:,None,None],uvm,uvb),'at_prop')); KEYS.append(('pad',None))
# --- shoulder pads
for s in(-1,1):
    AY,AZ=1508.,-34.; n1,n2=21,19; sa=np.linspace(180,376,n1); al=np.linspace(-1,1,n2)
    half=np.radians(np.interp(sa,[180,196,225,262,300,340,364,376],[30,50,68,70,56,45,38,28])); mid=np.radians(np.interp(sa,[180,250,376],[4,2,0]))
    prof=np.array([np.nanmax([min(v,125) for v in (ray(np.array([s*x,AY,AZ]),np.array([0,np.cos(t),np.sin(t)])) for t in np.radians(np.arange(-70,71,10))) if np.isfinite(v)]) for x in sa]); prof=np.maximum(gaussian_filter1d(prof,2.0,mode='nearest'),prof-1); print('arm',np.round(prof[::4]))
    bul=6+10*np.sin(np.linspace(0,np.pi,n1))**.8
    def shell(off):
        g=np.zeros((n1,n2,3))
        for i,x in enumerate(sa):
            t=mid[i]+half[i]*al; r=prof[i]+bul[i]*(1-.35*al**4)+off; g[i]=np.stack([np.full(n2,s*x),AY+np.cos(t)*r,AZ+np.sin(t)*r],1)
        return g
    uv=uvr('pad',np.repeat((.5+.5*al)[None],n1,0),np.repeat(np.linspace(0,1,n1)[:,None],n2,1)); Ou,In=shell(0),shell(-6)
    grid(Ou,uv,'arm%d'%s,In,'dark',flip=s>0); grid(In,uvr('dark',np.full((n1,n2),.5),np.full((n1,n2),.5)),'arm%d'%s,flip=s<0)
    t=np.radians(np.linspace(0,360,37)); rr_=[]   # the black band that holds it
    for q in t:
        v=[ray(np.array([s*x,AY,AZ]),np.array([0,np.cos(q),np.sin(q)])) for x in(300,320)]; v=[z for z in v if np.isfinite(z) and z<130]; rr_.append((max(v) if v else 70)+3.5)
    rr_=np.array(rr_); rr_=np.maximum(rr_,gaussian_filter1d(rr_,1.3,mode='wrap')); rr_[-1]=rr_[0]
    ring=lambda x,o_: np.stack([np.full(37,s*x),AY+np.cos(t)*(rr_+o_),AZ+np.sin(t)*(rr_+o_)],1)
    ribbon(ring(297,0),ring(322,0),'web','arm%d'%s,3,(ring(297,-3.5),ring(322,-3.5)),flip=s<0)
    for x,g in((205,-.62),(205,.62)):  # rivets
        i=np.interp(x,sa,range(n1)); hh=np.interp(x,sa,half); t0=np.interp(x,sa,mid)+hh*g; r0=np.interp(x,sa,prof+bul)-1; P=np.array([s*x,AY+np.cos(t0)*r0,AZ+np.sin(t0)*r0]); cyl(P,np.array([0,np.cos(t0),np.sin(t0)]),np.array([1.,0,0]),5,5,'metal','arm%d'%s,8)

# --- (DevJunior, 23.12.2026, 18:32: "faltan las coderas y los aditamentos del cinturon, las hombreras no tienen de donde sostenerse")
import re9_belt as bl, pickle
VT=caster(np.concatenate([T for (T,_,_),(k_,_) in zip(PCS,KEYS) if k_=='vest']))
UP=np.array([0,1.,0])
for s in(-1,1):
    n1=21; sa=np.linspace(180,376,n1)
    # straps from the harness' shoulders over to the pads, each with its buckle
    xs=np.linspace(112,214,13)
    pr=np.array([np.nanmax([min(v,125) for v in (ray(np.array([s*x,1508.,-34.]),np.array([0,np.cos(t),np.sin(t)])) for t in np.radians(np.arange(-70,71,10))) if np.isfinite(v)]) for x in sa]); pr=np.maximum(gaussian_filter1d(pr,2.0,mode='nearest'),pr-1)+6+10*np.sin(np.linspace(0,np.pi,n1))**.8
    for zc in(-6.,-62.):
        def hgt(x,z):
            o_=np.array([s*x,1380.,z]); v=[q for q in (ray(o_,UP),VT(o_,UP) if x<160 else np.nan) if np.isfinite(q)]; h=1380+max(v)
            if x>188: rr=np.interp(x,sa,pr)*.985; h=max(h,1508+np.sqrt(max(rr*rr-(z+34)**2,0)))
            return h
        lines=[]
        for z in(zc-12,zc,zc+12):
            h=np.array([hgt(x,z) for x in xs]); 
            for i in range(1,len(h)-1): h[i]=max(h[i],np.interp(xs[i],[xs[0],xs[-1]],[h[0],h[-1]])-14)   # pulled fairly taut
            lines.append(np.stack([s*xs,np.maximum(gaussian_filter1d(h,1.,mode='nearest'),h)+3.2,np.full(13,z)],1))
        Ls=np.stack(lines,1); u=1-np.abs(1-(np.linspace(0,2,13)%2)); uv=np.stack([uvr('web',u,np.full(13,v)) for v in(0,.5,1)],1); grid(Ls,uv,'link%d'%s,Ls-np.array([0,4,0]),'dark',flip=s>0)
        for i,tx_ in((1,'dark'),(11,'metal')):
            P=Ls[i,1]; d=Ls[i+1,1]-Ls[i-1,1]; d/=np.linalg.norm(d); z_=np.array([0,0,1.]); o_=np.cross(z_,d); o_=o_ if o_[1]>0 else -o_; box(P+o_*2,(z_,np.cross(o_,z_),o_),(33,17,7),tx_,'link%d'%s); 
            if tx_=='metal': box(P+o_*3.5,(z_,np.cross(o_,z_),o_),(23,7,7),'dark','link%d'%s)
    # elbow: a knitted sleeve that bends with the arm, a hard cap behind it
    AY,AZ=1508.,-34.; xe=np.linspace(378,498,16); t=np.radians(np.linspace(0,360,37)); RR=np.zeros((16,37))
    for i,x in enumerate(xe):
        for j,q in enumerate(t):
            v=ray(np.array([s*x,AY,AZ]),np.array([0,np.cos(q),np.sin(q)])); RR[i,j]=v if np.isfinite(v) and v<125 else np.nan
    for i in range(16): g_=np.isfinite(RR[i]); RR[i]=np.interp(t,t[g_],RR[i][g_],period=2*np.pi)
    R2=np.stack([hull_r(t[:-1],RR[i][:-1]) for i in range(16)]); R2=np.c_[R2,R2[:,:1]]; R2=gaussian_filter1d(R2,1,axis=0,mode='nearest'); R2=np.maximum(R2,RR)
    off=np.full(16,3.); off[[0,1,-2,-1]]=4.5
    def el(o_): r_=R2+(off+o_)[:,None]; return np.stack([np.repeat(s*xe[:,None],37,1),AY+np.cos(t)[None]*r_,AZ+np.sin(t)[None]*r_],2)
    u=np.linspace(0,1,37); u=1-np.abs(1-(u*4%2)); uv=uvr('knit',np.repeat(u[None],16,0),np.repeat(np.linspace(0,1,16)[:,None],37,1)); Q=el(0)
    grid(Q,uv,'skin',Q+(el(-5)-Q),'dark',flip=s>0)
    n3,n4=13,13; xc=np.linspace(396,480,n3); al=np.linspace(-1,1,n4); hf=np.radians(np.interp(xc,[396,406,424,452,470,480],[26,42,54,54,42,26])); c0=np.radians(270.)
    def cap(o_):
        g=np.zeros((n3,n4,3))
        for i,x in enumerate(xc):
            q=c0+hf[i]*al; r_=np.array([np.interp(x,xe,[np.interp(z,t,R2[k_]) for k_ in range(16)]) for z in q]); r_=np.maximum(r_,r_.max()*.93)+4+12*np.sin(np.pi*i/(n3-1))**.7*(1-.45*al**2)+o_; g[i]=np.stack([np.full(n4,s*x),AY+np.cos(q)*r_,AZ+np.sin(q)*r_],1)
        return g
    uv=uvr('pad',np.repeat((.5+.5*al)[None],n3,0),np.repeat(np.linspace(0,1,n3)[:,None],n4,1)); grid(cap(0),uv,'elb%d'%s,cap(-7),'dark',flip=s>0)
    for x in(388,488):  # its two bands
        w_=6.5; f_=lambda x_,o_: np.stack([np.full(37,s*x_),AY+np.cos(t)*(np.array([np.interp(x_,xe,R2[:,j]) for j in range(37)])+o_),AZ+np.sin(t)*(np.array([np.interp(x_,xe,R2[:,j]) for j in range(37)])+o_)],1)
        ribbon(f_(x-w_,8),f_(x+w_,8),'web','skin',3,(f_(x-w_,2),f_(x+w_,2)),flip=s<0)
# --- his belt in place of ours: holster, magazine pouches, bag, light, dagger; its buckle from the other export; a flash grenade
LIFT=np.array([0,16.,0]); f1=pickle.load(open('/tmp/rq/fbx.pkl','rb'))
RED={'Set00_Belt_Cloth1_Mat':3600,'Set00_Belt_Plastic_Mat':2300,'Set00_Belt_Cloth2_Mat':1100,'Set00_Belt_Cloth3_Mat':1000,'Light_Plastic_Mat':700,'PushDaggerKnifeSheath_Mat':900}
for key,ns in (('belt',bl.BT_),('propb',bl.PB)):
    for nm in ns:
        P,N,T,tr=rq.piece(nm)
        if nm in RED: V,VN,WT,F,_,_=B.reduce(P,tr,T,RED[nm]); P,T,tr=V,WT.reshape(-1,2),np.stack([F,F,np.arange(len(F)*3).reshape(-1,3)],2)
        X=P[tr[:,:,0]].copy(); far=np.clip((-X[...,0]-186)/14,0,1); X[...,0]+=far*16   # the hip holster closer to the thigh
        PCS.append((X+LIFT,T[tr[:,:,2]],'hip')); KEYS.append((key,None))
P,tr,N,T=f1['Set01_Belt_Metal_Mat']; P=rq.mv(P*rq.s_+rq.t_); X=P[tr[:,:,0]]+LIFT; print('buckle',X.min((0,1)).round(),X.max((0,1)).round()); PCS.append((X,np.repeat(uvr('metal',[.3,.7,.5],[.3,.3,.7])[None],len(X),0),'hip')); KEYS.append(('pad',None))
gc_=np.array([-124.,1074.,158.]); 
for y,r_,h_,tx_ in ((0,19,56,'olive'),(15,21,9,'yellow'),(33,14,12,'metal'),(43,9,10,'dark')): cyl(gc_+UP*y,UP,np.array([0,0,1.]),r_,h_,tx_,'hip',16)
box(gc_+np.array([-13,30,6.]),(np.array([1.,0,0]),UP,np.array([0,0,1.])),(5,44,9),'metal','hip'); box(gc_+np.array([4,46,-10.]),(np.array([1.,0,0]),UP,np.array([0,0,1.])),(26,34,14),'dark','hip')
HARN|={0,3,8,9,10}
# --- weights, normals, model
exec(src_txt.split('# ---- weights, normals, model\n')[1].split('Ps,Ns,Us,Ws=')[0])
wat={}
for key in('prop',):
    A=np.concatenate([p[0].reshape(-1,3) for p in PCS if p[2]=='at_'+key]); c=A[A[:,1]>np.percentile(A[:,1],40)].mean(0); wat[key]=norm({b:v for b,v in knn(c[None],60,30)[0].items() if b in(0,1,2)})
print('carried by',wat)
G_={}
for (T,U_,mode),(key,_) in zip(PCS,KEYS):
    fn=np.cross(T[:,1]-T[:,0],T[:,2]-T[:,0]); A=np.linalg.norm(fn,axis=1); ok=A>1e-3
    if not ok.any(): continue
    T,U_,fn=T[ok],U_[ok],fn[ok]/A[ok][:,None]; A=A[ok]
    u2,i2=np.unique(np.round(T.reshape(-1,3),1),axis=0,return_inverse=True); i2=i2.reshape(-1); by=[[] for _ in u2]
    for c_,i in enumerate(i2): by[i].append(c_//3)
    N=np.zeros((len(T)*3,3))
    for c_,i in enumerate(i2): q=by[i]; g=fn[q]@fn[c_//3]>.5; v=(fn[q][g]*A[q][g][:,None]).sum(0); N[c_]=v/np.linalg.norm(v)
    if mode=='rigid': wu=[norm(knn(u2.mean(0)[None],40,25)[0])]*len(u2)
    elif mode.startswith('at_'): wu=[wat[mode[3:]]]*len(u2)
    elif mode=='hip': wu=[{17:1.0}]*len(u2)
    elif mode=='skin': wu=[norm(x) for x in knn(u2,14,10)]
    elif mode.startswith('elb'): s=int(mode[3:]); q=(8 if s<0 else 14); wu=[{q-1:.5,q:.5}]*len(u2)
    elif mode.startswith('link'):
        s=int(mode[4:]); m=(bp[:,0]*s>215)&(bp[:,0]*s<330); acc={}
        for i in np.where(m)[0]:
            for b,v in bw[i].items(): acc[b]=acc.get(b,0)+v
        aw=norm(acc,2); wu=[]
        for p_,x in zip(u2,knn(u2,24,14)):
            f=np.clip((abs(p_[0])-140)/52,0,1); z=sum(x.values()); d={b:v/z*(1-f) for b,v in x.items()}
            for b,v in aw.items(): d[b]=d.get(b,0)+v*f
            wu.append(norm(d))
    elif mode.startswith('arm'):
        s=int(mode[3:]); m=(bp[:,0]*s>215)&(bp[:,0]*s<330); acc={}
        for i in np.where(m)[0]:
            for b,v in bw[i].items(): acc[b]=acc.get(b,0)+v
        wu=[norm(acc,2)]*len(u2)
    else: wu=[norm(x) for x in knn(u2,*((60,30) if mode=='stiff' else (24,14)))]
    G_.setdefault(key,[]).append((T.reshape(-1,3),N,U_.reshape(-1,2),[wu[i] for i in i2]))
imgs=G.tpl_images(E[1]); hd=bytes(imgs[14][0]); tex_={'vest':rq.TX['vest'],'hol':rq.TX['hol'],'prop':rq.TX['prop'],'pad':Image.open('atlas2.png').convert('RGBA')}
def dim(im):  # the laser-cut belt's white mask areas: dark cloth
    x=np.asarray(im.convert('RGBA'),np.float32).copy(); l=x[...,:3].mean(-1); f=np.clip((l-70)/40,0,1)[...,None]; x[...,:3]=x[...,:3]*(1-f)+26*f; return Image.fromarray(x.astype(np.uint8),'RGBA')
tex_['belt']=dim(bl.tx('Props',512)); tex_['propb']=bl.tx('Props_B',256)
def lift(im,g):  # a shade lighter than the black shirt, so that the harness reads on it
    x=np.asarray(im.convert('RGBA'),np.float32).copy(); l_=x[...,:3].mean(-1,keepdims=True); x[...,:3]=np.clip((l_*.7+x[...,:3]*.3)*g*[.98,1.,1.]+3,0,235); return Image.fromarray(x.astype(np.uint8),'RGBA')
for p,Pc,Nc,UVc,wc in bc:   # the buckle painted on our trousers, under his belt
    if body[p+0xC]!=12: continue
    m=(np.abs(Pc[...,0]).max(1)<75)&(Pc[...,1].min(1)>1085)&(Pc[...,2].mean(1)>0)
    if not m.any(): continue
    im=np.array(tex(imgs[12]))[...,:4].astype(np.float32); H_,W__=im.shape[:2]; mk=np.zeros((H_,W__),np.uint8); import cv2
    for q in UVc[m]: cv2.fillConvexPoly(mk,np.round(np.c_[q[:,0]*W__,(1-q[:,1])*H_]).astype(np.int32),1)
    mk=cv2.dilate(mk,np.ones((5,5),np.uint8)); l=im[...,:3].mean(-1); f=(np.clip((l-32)/14,0,1)*mk)[...,None]; print('trousers buckle texels',int(f.sum())); im[...,:3]=im[...,:3]*(1-f)+15*f
    imgs[12]=G.encode_image(Image.fromarray(im.astype(np.uint8),'RGBA'),bytes(imgs[12][0]))
for k_ in(8,10): imgs[k_]=G.encode_image(Image.new('RGBA',(8,8),(30,30,30,255)),bytes(imgs[k_][0]))
slot={}
for key,k_ in (('vest',14),('prop',0),('pad',15),('belt',3),('propb',9)):
    im=G.encode_image(lift(tex_[key],{'vest':1.2,'hol':1.3,'prop':1.3,'pad':1.25,'belt':.95,'propb':1.0}[key]),hd)
    if k_ is None: imgs.append(im); k_=len(imgs)-1
    else: imgs[k_]=im
    slot[key]=k_
E[1]=G.build_tpl(imgs)
hdr=None; P_,N_,U2,W_,parts=[],[],[],[],[]; o=0
for p,Pc,Nc,UVc,wc in bc:
    t=body[p+0xC]
    if t==13:  # our buckle: his belt has its own
        kp=~((np.abs(Pc[...,0]).max(1)<52)&(Pc[...,1].min(1)>1050)); wc=[w for k_,w in zip(np.repeat(kp,3),wc) if k_]; Pc,Nc,UVc=Pc[kp],Nc[kp],UVc[kp]
    if t in(5,6,11):  # the skin under the elbow sleeves: not drawn (it came through when the arm bends)
        ax_=np.abs(Pc[...,0]); kp=~((ax_.min(1)>384)&(ax_.max(1)<492)); print('skin under the sleeves',t,int((~kp).sum())); wc=[w for k_,w in zip(np.repeat(kp,3),wc) if k_]; Pc,Nc,UVc=Pc[kp],Nc[kp],UVc[kp]
        if not len(Pc): continue
    if t in HARN: hdr=body[p:p+0x18] if t==14 else hdr; continue
    n=len(Pc)*3; P_.append(Pc.reshape(-1,3)); N_.append(Nc.reshape(-1,3)); U2.append(UVc.reshape(-1,2)); W_+=wc; i=np.arange(o,o+n).reshape(-1,3); o+=n; parts.append((bytes(body[p:p+0x18]),np.stack([i]*3,2)))
for key,L_ in G_.items():
    h=bytearray(hdr); h[0xC]=slot[key]; n=0
    for a1,b1,c1,d1 in L_: P_.append(a1); N_.append(b1); U2.append(c1); W_+=d1; n+=len(a1)
    i=np.arange(o,o+n).reshape(-1,3); o+=n; parts.append((bytes(h),np.stack([i]*3,2))); print(key,n//3,'triangles, picture',slot[key])
P_,N_,U2=map(np.concatenate,(P_,N_,U2)); model=HF.build_model(body,P_,N_,U2,parts); per=[]
for wd in W_:
    t=sorted(wd.items(),key=lambda x:-x[1])[:3]; z=sum(v for _,v in t); per.append(tuple((b,100.*v/z) for b,v in t))
order=B.model_positions_order(P_,model); print('weights',H.write_weights(model,[per[i] for i in order])[:2]); E[0]=bytes(model)
bb=U.build_body(E,a.types); open(out,'wb').write(U.build_archive(a,bb)); print('data',len(bb),'of 8388608')
