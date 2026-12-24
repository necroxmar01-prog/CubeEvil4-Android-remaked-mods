import sys,ctypes; sys.path[:0]=[__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),d) for d in ('..','../../..')]
import numpy as np, struct
from PIL import Image, ImageDraw
import uhd_skin_convert as U, skin_graft as G, skin_body_fbx as B
L=ctypes.CDLL('./r.so')
def tex(im):
    h,d=im; hh,ww=struct.unpack_from('>HH',h,0) ; f=struct.unpack_from('>I',h,4)[0]
    return U.decode_gx(hh,ww,f,d)
def load(p):
    a=U.Archive(open(p,'rb').read(),'>'); return a,[bytes(a.entry(i)) for i in range(len(a.offsets))]
PAL={0:1,6:1,9:1,12:1,2:3,4:3,5:3}
def soup(E,ents,only=None,pal=PAL):
    out=[]; c={}
    for e in ents:
        if len(E[e])<200: continue
        for (p,P,N,UV,w) in B.model_corners(E[e]):
            t=E[e][p+0xC]
            if only and (e,t) not in only: continue
            k=(pal.get(e,13),t)
            if k not in c:
                ims=c.setdefault(('i',k[0]),None) or G.tpl_images(E[k[0]]); c[('i',k[0])]=ims
                try: c[k]=np.ascontiguousarray(np.array(tex(ims[t])),dtype=np.uint8)
                except Exception as x: c[k]=np.full((8,8,4),255,np.uint8)
            out.append((np.asarray(P,float),np.asarray(N,float),np.asarray(UV,float),c[k],(e,t),w))
    return out
def draw(s,yaw=0,at=(0,1300,0),h=760,size=(520,640),cull=1,pitch=0):
    W,H=size; Z=np.full((H,W),1e9,np.float32); I=np.full((H,W,3),70,np.uint8); cy,sy,cp,sp=np.cos(yaw),np.sin(yaw),np.cos(pitch),np.sin(pitch)
    R=np.array([[cy,0,-sy],[0,1,0],[sy,0,cy]]); R=np.array([[1,0,0],[0,cp,-sp],[0,sp,cp]])@R; k=H/h; lt=np.array([.35,.45,.82]); lt/=np.linalg.norm(lt)
    for P,N,UV,T,_,_ in sorted(s,key=lambda q:q[3].shape[2]>3 and q[4][0]==5):
        q=(P-np.array(at,float))@R.T; n=N@R.T; n=n/np.maximum(np.linalg.norm(n,axis=-1,keepdims=True),1e-6)
        V=np.zeros(P.shape[:2]+(6,),np.float32); V[...,0]=W/2+q[...,0]*k; V[...,1]=H/2-q[...,1]*k; V[...,2]=-q[...,2]; V[...,3]=UV[...,0]; V[...,4]=1-UV[...,1]; V[...,5]=.55+.75*np.clip(n@lt,0,1)
        V=np.ascontiguousarray(V); T=np.ascontiguousarray(T)
        L.tri(V.ctypes.data_as(ctypes.c_void_p),len(V),T.ctypes.data_as(ctypes.c_void_p),T.shape[1],T.shape[0],Z.ctypes.data_as(ctypes.c_void_p),I.ctypes.data_as(ctypes.c_void_p),W,H,cull,ctypes.c_float(100))
    return Image.fromarray(I)
def sheet(ss,out,yaws=(0,.7,3.1416,-1.57),**k):
    rows=[]
    for name,s in ss:
        r=[draw(s,y,**k) for y in yaws]; ImageDraw.Draw(r[0]).text((6,6),name,fill=(255,255,0)); rows.append(np.hstack([np.array(i) for i in r]))
    Image.fromarray(np.vstack(rows)).save(out)
