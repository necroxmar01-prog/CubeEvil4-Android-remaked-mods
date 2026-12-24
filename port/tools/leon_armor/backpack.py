"""The backpack (DevJunior, 23.12.2026) on Leon: rigid on his chest (joint 2), its straps over the shoulders and under the arms on each
outfit, the long weapon between his back and it. pack.py JACKET[,JACKET2] SHIRT ARMOUR OUT.dat"""
import sys
args=sys.argv[1:]; HEAD=open('/tmp/rj/w/armor.py').read().split('# belts\n')[0]
sys.path[:0]=['/tmp/rj/w','/home/claude/cubeevil4-android-remaked-mods/port/tools']
import mod_items as MI, glob, cv2
import skin_hair_fbx as HX
from rd import *
fb=HX.meshes(HX.load_fbx(glob.glob('/tmp/hb/m/*.fbx')[0])); v=list(fb.values())[0]; v=v[0] if isinstance(v,list) else v
P0,tr,N0,T0=v; BP=P0[tr[:,:,0]].astype(float); BN=N0[tr[:,:,1]].astype(float); BT0=T0[tr[:,:,2]].astype(float); BASE=Image.open(glob.glob('/tmp/hb/m/*/*.jpg')[0]).convert('RGBA')
SCL=np.array([.40,.40,.40*.60]); YB=1150.
# strap texture: webbing 0..95, metal 96.., dark pad below (128 x 128)
rng=np.random.default_rng(3); yy,xx=np.mgrid[0:128,0:128]; g=30+9*np.sin(xx*1.05)+7*((yy//3)%2); g=np.where((yy<5)|((yy>58)&(yy<64)),g*.55,g); w_=np.dstack([g,g*1.0,g*.97]); w_[64:,:64]=(np.clip(27+rng.normal(0,3,(64,64)),15,40))[...,None]; w_[64:,64:]=np.array([88,84,74])
WEBI=Image.fromarray(np.dstack([np.clip(w_,0,255),np.full((128,128),255)]).astype(np.uint8),'RGBA')
def one(srcs,pl):
    """the worn model for an outfit: triangles per texture with weights"""
    env={}
    sys.argv=['x',srcs[0],'/dev/null']
    h=HEAD.replace("YS=np.arange(1165,1345,10.)","YS=np.arange(1165,1405,10.)").replace("len(YS)-1","len(YS)-1")
    # the cloth: every model of the outfit's torso (shirt, jacket, armour), Leon's body for the weights
    i=h.index("BT=np.concatenate"); j=h.index("bp=np.concatenate")
    h=h[:i]+"BT=CLOTH; BT=BT[(BT[...,1].min(1)>1000)&(np.abs(BT[...,0]).max(1)<240)]\n"+h[j:]
    h=h.replace("if body[c[0]+0xC] in (5,6)]","if True]").replace("for c in bc if body[c[0]+0xC] in (5,6) for w in c[4]","for c in WB for w in c[4]").replace("for c in bc if True","for c in WB")
    h=h.replace("bp=np.concatenate([c[1].reshape(-1,3) for c in bc","bp=np.concatenate([c[1].reshape(-1,3) for c in WB")
    cl=[]; WB=None
    for s_ in srcs:
        a,E=load(s_); m0=B.model_corners(E[0]); m6=B.model_corners(E[6]) if pl==0 else []
        cl+=[c[1] for c in m0+m6]
        if WB is None: WB=[c for c in (m6 if pl==0 else m0) if c[1][...,1].max()>1200]
    env.update(CLOTH=np.concatenate(cl).astype(float),WB=WB,__name__='x'); exec(h,env)
    torso,ribbon,box,sh_,add=env['torso'],env['ribbon'],env['box'],None,env['add']; PCS=env['PCS']; ray=env['ray']; hull_r=env['hull_r']; gf=env['gaussian_filter1d']; mc=env['map_coordinates']
    env['RECT'].clear(); env['RECT'].update(web=(0,0,128,64),dark=(4,68,56,56),metal=(68,68,56,56))
    env['uvr'].__globals__['uvr']=lambda n,u,v:(lambda r:np.stack([(r[0]+1+np.asarray(u)*(r[2]-2))/128,1-(r[1]+1+np.asarray(v)*(r[3]-2))/128],-1))(env['RECT'][n]); uvr=env['uvr']
    # his back between the shoulder blades
    zb=min(-ray(np.array([x,y,0.]),np.array([0,0,-1.])) for x in(-90,-45,0,45,90) for y in range(1260,1450,20)); zi=zb-44.   # the weapon's room
    q=BP*SCL; q[...,2]-=q[...,2].max(); X=np.stack([-q[...,0],q[...,1]+YB,-(q[...,2])],2)   # its front (the round lid lock) outwards
    # source z+ is the display side: turned half round about y
    q=BP*SCL; X=np.stack([-q[...,0],q[...,1]+YB,-q[...,2]],2); X[...,2]+=zi-X[...,2].max(); NN=np.stack([-BN[...,0],BN[...,1],-BN[...,2]],2)/ (np.array([1,1,.6]))
    fr=(np.array([1.,0,0]),np.array([0,1.,0]),np.array([0,0,-1.]))
    # the padded frame between his back and the pack (the weapon passes through it unseen)
    for x in(-62,62): box(np.array([x,1345,(zb+zi)/2+4]),fr,(64,300,zb-zi+18),'dark','pack')
    box(np.array([0,1455,(zb+zi)/2+2]),fr,(150,52,zb-zi+10),'dark','pack'); box(np.array([0,1225,(zb+zi)/2+2]),fr,(170,46,zb-zi+10),'dark','pack')
    PH=np.radians(np.arange(-90,271,3)); CY,CZ=1430.,-20.
    for s in(-1,1):
        XS=np.arange(70,150,8.); SR=[]
        for x in XS:
            r=np.array([ray(np.array([s*x,CY,CZ]),np.array([0,np.sin(p),np.cos(p)])) for p in PH]); q_=hull_r(PH[:-1],np.minimum(r[:-1],330)); SR.append(np.r_[q_,q_[0]])
        SR=gf(np.array(SR),1.,axis=0,mode='nearest')
        def sh(x,ph,off):
            r=mc(SR,[np.clip((np.broadcast_to(x,ph.shape)-70)/8,0,len(XS)-1),(np.degrees(ph)+90)/3],order=1)+off; return np.stack([np.broadcast_to(s*x,ph.shape),CY+np.sin(ph)*r,CZ+np.cos(ph)*r],1)
        fine=np.radians(np.arange(-80,262,1.)); p=sh(np.full(len(fine),108.),fine,0); top=p[:,1].argmax(); i0=np.where(p[:top,1]>=1352)[0][0]; i1=top+np.where(p[top:,1]>=1520)[0][-1]
        L=np.r_[0,np.cumsum(np.linalg.norm(np.diff(p[i0:i1+1],axis=0),axis=1))]; n=30; ph=np.interp(np.linspace(0,L[-1],n),L,fine[i0:i1+1]); u=np.linspace(0,1,n)
        xc=np.interp(u,[0,.35,.7,1],[122,114,106,92]); w=np.interp(u,[0,.06,.7,1],[30,50,50,44])
        e=[sh(xc+k*w/2,ph,o) for k,o in((-1,9),(0,12),(1,9))]; b=[sh(xc+k*w/2,ph,0) for k in(-1,0,1)]
        env['grid'](np.stack(e,1),np.stack([uvr('dark',np.abs((u*8)%2-1),np.full(n,v_)) for v_ in(.05,.5,.95)],1),'cloth',np.stack(b,1),'dark',flip=s>0)
        w2=w*.42; e=[sh(xc+k*w2/2,ph,o) for k,o in((-1,13),(0,14),(1,13))]; b=[sh(xc+k*w2/2,ph,9) for k in(-1,0,1)]
        env['grid'](np.stack(e,1),np.stack([uvr('web',np.abs((u*6)%2-1),np.full(n,v_)) for v_ in(0,.5,1)],1),'cloth',np.stack(b,1),'dark',flip=s>0)
        # into the pack's top: from the shoulder blade to its shell
        E_=sh(np.full(1,92.),ph[-1:],10)[0]; F_=np.array([s*84.,1512.,zi-14.]); ln=np.linspace(0,1,5)[:,None]; mid=E_*(1-ln)+F_*ln; o_=np.array([0,1.,0]); r_=np.array([1.,0,0])
        ribbon(mid-r_*22,mid+r_*22,'web','pack2',1,(mid-r_*22-o_*6,mid+r_*22-o_*6),flip=True); ribbon(mid-r_*22,mid+r_*22,'web','pack2',1,None,flip=False)
        # below: from the strap's end round his side to the pack's foot
        pe=sh(np.full(1,122.),ph[:1],0)[0]; a0=np.degrees(np.arctan2(abs(pe[0]),pe[2])); n=26; u=np.linspace(0,1,n); th=np.radians(s*(a0+(152-a0)*u)); y=np.interp(u,[0,.45,1],[1356,1275,1215])
        A,B_=torso(th,y+11,7),torso(th,y-11,7); ribbon(A,B_,'web','cloth',4,(torso(th,y+11,1),torso(th,y-11,1)),flip=s>0)
        a_=torso(th[-1:],y[-1:],7)[0]; F_=np.array([s*88.,1212.,zi-12.]); mid=a_*(1-ln)+F_*ln
        ribbon(mid+o_*11,mid-o_*11,'web','pack2',1,None,flip=s>0); ribbon(mid+o_*11,mid-o_*11,'web','pack2',1,None,flip=s<0)
        # the buckle where they meet, a slide higher up
        for k,sz,t_ in((0,(40,30,12),'dark'),(3,(56,12,10),'metal')):
            c=sh(np.array([xc[k]]),ph[k:k+1],15)[0]; d=sh(np.array([xc[k]]*2),np.array([ph[k]-.05,ph[k]+.05]),15); d=d[1]-d[0]; d/=np.linalg.norm(d); o2=np.cross(d,r_); o2=o2 if o2[2]>0 else -o2; box(c,(np.cross(d,o2),d,o2),sz,t_,'rigid')
    # chest strap
    xs=np.linspace(-100,100,13); z=np.array([max(ray(np.array([x,y_,0.]),np.array([0,0,1.])) for y_ in(1412,1424)) for x in xs]); hz=np.array([max(np.interp(x,[xs[i],xs[j]],[z[i],z[j]]) for i in range(13) for j in range(13) if xs[i]<=x<=xs[j] and i<j) for x in xs]); z=hz+9
    A=np.stack([xs,np.full(13,1427.),z],1); B_=np.stack([xs,np.full(13,1409.),z],1); ribbon(A,B_,'web','cloth',3,(A-[0,0,6],B_-[0,0,6]),flip=False); box(np.array([0,1418,z[6]+3]),(np.array([1.,0,0]),np.array([0,1.,0]),np.array([0,0,1.])),(40,26,9),'dark','rigid')
    knn=env.get('knn'); tree,bp,bw=env['tree'],env['bp'],env['bw']
    def kn(P,k,sig):
        d,j=tree.query(P,k=k); W=np.exp(-(d-d[:,:1])/sig); o=[]
        for i in range(len(P)):
            a_={}
            for q,v in zip(j[i],W[i]):
                t=sum(bw[q].values())
                for b,x in bw[q].items():
                    if b<26: a_[b]=a_.get(b,0)+v*x/t
            o.append(a_)
        return o
    def norm(w,k=3): t=sorted(w.items(),key=lambda x:-x[1])[:k]; z=sum(v for _,v in t) or 1; return {b:v/z for b,v in t if v/z>.03} or {2:1.}
    gr=[(0,X.reshape(-1,3),NN.reshape(-1,3),BT0.reshape(-1,2),[{2:1.}]*(len(X)*3))]
    for T,U_,mode in PCS:
        fn=np.cross(T[:,1]-T[:,0],T[:,2]-T[:,0]); A=np.linalg.norm(fn,axis=1); ok=A>1e-3; T,U_,fn=T[ok],U_[ok],fn[ok]/A[ok][:,None]
        uq,iv=np.unique(np.round(T.reshape(-1,3),1),axis=0,return_inverse=True); iv=iv.reshape(-1); acc=np.zeros((len(uq),3)); 
        N=np.repeat(fn,3,0); by=[[] for _ in uq]; [by[i].append(k//3) for k,i in enumerate(iv)]
        for k,i in enumerate(iv): f=fn[by[i]]; z_=f[f@fn[k//3]>.6].sum(0); N[k]=z_/np.linalg.norm(z_)
        if mode=='pack': W=[{2:1.}]*len(uq)
        elif mode=='rigid': W=[norm(kn(uq.mean(0)[None],40,25)[0])]*len(uq)
        else:
            W=[norm(x) for x in kn(uq,30,16)]
            if mode=='pack2':
                t=np.clip((uq[:,2]-(zi-4))/max(zb-zi,1),0,1); W=[norm({**{b:v*f for b,v in w.items()},2:w.get(2,0)*f+1-f}) for w,f in zip(W,t)]
        gr.append((1,T.reshape(-1,3),N,U_.reshape(-1,2),[W[i] for i in iv]))
    print('costume',pl,'back at %.0f, pack from %.0f to %.0f, y %.0f..%.0f'%(zb,zi,X[...,2].min(),X[...,1].min(),X[...,1].max()),'triangles',sum(len(g[1])//3 for g in gr)); return gr
def model(tmpl,gr,ntex,skinned=True):
    plain=bytes(bytearray(bytes(12)+b'\x00\xff\xff\xff'+bytes(4)+b'\x00\x00\x00\xff')); gs=[]; W=[]
    for k in(0,1):
        s=[g for g in gr if g[0]==k]
        if not s: continue
        h=bytearray(plain); h[0xC]=k; gs.append((h,*(np.concatenate([g[i] for g in s]).reshape(-1,3,c) for i,c in((1,3),(2,3),(3,2))))); W+=[w for g in s for w in g[4]]
    if not skinned: return MI.build(tmpl,gs,ntex)
    per=[tuple((b,100.*v) for b,v in w.items()) for w in W]; return MI.build(tmpl,gs,ntex,per)
if __name__=='__main__':
    jac,shirt,arm,out=args; a,E=load(shirt); ih=G.tpl_images(E[1])[12][0]
    tb=bytearray(E[0]); tb[0x20]&=0x7F
    imgs=[MI.colour_image(BASE,(1024,1024) if False else (512,512),ih,False),MI.colour_image(WEBI,(128,128),ih,False)]; tpl=G.build_tpl(imgs)
    # winding: the FBX front faces must turn as Leon's
    P,N=(np.concatenate(x) for x in zip(*[(c[1],c[2]) for c in B.model_corners(E[0])])); wl=np.einsum('ij,ij->i',np.cross(P[:,1]-P[:,0],P[:,2]-P[:,0]),N.mean(1)).sum()>0; wb=np.einsum('ij,ij->i',np.cross(BP[:,1]-BP[:,0],BP[:,2]-BP[:,0]),BN.mean(1)).sum()>0
    print('winding same',wl==wb)
    if wl!=wb: BP=BP[:,::-1]; BN=BN[:,::-1]; BT0=BT0[:,::-1]
    rows=[]; ent=[(b'TPL\x00',tpl)]
    for c,s_ in((0,jac.split(',')),(1,[shirt]),(2,[arm])): rows.append((0x11,3,c,len(ent),0)); ent.append((b'BIN\x00',model(tb,one(s_,c),2)))
    # the shop's, the case screen's and the examine view: alone, centred
    X=BP*.40*np.array([1,1,.8]); c=(X.reshape(-1,3).min(0)+X.reshape(-1,3).max(0))/2; g=[(0,(X-c).reshape(-1,3),BN.reshape(-1,3),BT0.reshape(-1,2),[{0:1.}]*(len(X)*3))]
    t=MI.rigid_template('/tmp/pcw/PC Weapons/em/wep07.drs')
    for k,z in((1,.75),(2,1.)): rows.append((0x11,k,0,len(ent),0)); ent.append((b'BIN\x00',model(t,[(0,g[0][1]*z,*g[0][2:])],2,False)))
    d=MI.pack(rows,ent); open(out,'wb').write(d); print(len(d),'bytes',[len(e[1]) for e in ent])
