#!/usr/bin/env python3
"""The title menu's night scene (runtime/title_scene.cpp, 26.12.2026): draws its silhouettes, clouds and mist, an own work of
this project (nothing of any game), and writes them as one packed file.

  title_scene.py OUT.bin [PREVIEW.png]

The file: "TSC1", the number of pictures (u32 little-endian), then per picture width u16, height u16, the number of packed
bytes u32, the bytes. All are masks of 16 or 256 steps: bits 4 (silhouettes) or 8. A picture of 4 bits: runs, one byte
each, the value in the low and the length - 1 in the high nibble (15: a further byte with the rest follows, 255 again one
more). A picture of 8 bits: the texels as they are (soft noise does not pack). The length tells which: an 8-bit picture has
exactly width x height bytes.
"""
import numpy as np, cv2, math, struct, sys
W,H=1280,592
rng=np.random.default_rng(11)
def noise(w,h,cells,oct=5,seed=0):   # tiles in x and y
    r=np.random.default_rng(seed); out=np.zeros((h,w),np.float32); a=1; tot=0
    for o in range(oct):
        cx,cy=cells[0]*2**o,cells[1]*2**o
        g=r.random((cy,cx)).astype(np.float32); g=np.pad(g,((2,2),(2,2)),mode='wrap')
        sx,sy=w/cx,h/cy
        X=(np.arange(w,dtype=np.float32)+.5)/sx+1.5; Y=(np.arange(h,dtype=np.float32)+.5)/sy+1.5
        mx,my=np.meshgrid(X,Y); out+=a*cv2.remap(g,mx,my,cv2.INTER_CUBIC); tot+=a; a*=.52
    out/=tot; lo,hi=np.percentile(out,(2,98)); return np.clip((out-lo)/(hi-lo),0,1)
M=80  # margin for the drift
WW=W+2*M
def tree(img,x,y,ang,ln,th,r,depth):
    if depth==0 or ln<3: return
    steps=max(3,int(ln/9)); px,py=x,y
    for i in range(steps):
        ang+=r.normal(0,.09); nx,ny=px+math.cos(ang)*ln/steps,py+math.sin(ang)*ln/steps
        t=th*(1-.45*i/steps)
        cv2.line(img,(int(px*8),int(py*8)),(int(nx*8),int(ny*8)),255,max(1,int(round(t))),cv2.LINE_AA,3)
        if i>steps*.35 and r.random()<.42: tree(img,nx,ny,ang+r.choice([-1,1])*r.uniform(.45,1.05),ln*r.uniform(.35,.6),t*.55,r,depth-1)
        px,py=nx,ny
    for s in(-1,1): tree(img,px,py,ang+s*r.uniform(.2,.55),ln*r.uniform(.55,.75),th*.52,r,depth-1)
def trees(n,base,height,thick,seed,xs=None,dep=6):
    r=np.random.default_rng(seed); m=np.zeros((H,WW),np.uint8)
    xs=xs if xs is not None else np.linspace(-20,WW+20,n)+r.uniform(-30,30,n)
    for x in xs: tree(m,x,base+r.uniform(-4,16),-math.pi/2+r.normal(0,.07),height*r.uniform(.8,1.15),thick*r.uniform(.8,1.3),r,dep)
    return m
def ground(m,base,amp,seed,grass=0):
    r=np.random.default_rng(seed); n=noise(WW,8,(5,1),4,seed)[0]; ys=(base-n*amp).astype(int)
    for x in range(WW): m[ys[x]:,x]=255
    if grass:
        for _ in range(int(WW*1.6)):
            x=r.integers(0,WW); l=r.uniform(.3,1)*grass; a=r.normal(0,.35)
            cv2.line(m,(int(x),int(ys[x]+3)),(int(x+math.sin(a)*l),int(ys[x]-l)),255,1,cv2.LINE_AA)
    return ys
f=lambda m:m.astype(np.float32)/255
# far hills and wood
far=trees(46,372,74,3,1,dep=5); ground(far,384,34,2)
mid=trees(17,430,128,7,3,dep=6); my=ground(mid,446,30,4,6)
# the chapel and two houses on the hill, their windows apart
house=np.zeros((H,WW),np.uint8); lit=np.zeros((H,WW),np.float32)
def poly(p,v=255,im=house): cv2.fillPoly(im,[np.array(p,np.int32)],v,cv2.LINE_AA)
cx=M+905; gy=428
poly([(cx-34,gy),(cx-34,gy-92),(cx,gy-150),(cx+34,gy-92),(cx+34,gy)])
poly([(cx+30,gy),(cx+30,gy-60),(cx+52,gy-88),(cx+142,gy-88),(cx+160,gy-58),(cx+160,gy)])
cv2.line(house,(cx,gy-150),(cx,gy-178),255,3,cv2.LINE_AA); cv2.line(house,(cx-9,gy-168),(cx+9,gy-168),255,3,cv2.LINE_AA)
poly([(cx-190,gy+8),(cx-190,gy-34),(cx-204,gy-34),(cx-146,gy-74),(cx-88,gy-34),(cx-102,gy-34),(cx-102,gy+8)])
poly([(cx-34,gy-2),(cx-34,gy+24),(cx+160,gy+24),(cx+160,gy-2)]); poly([(cx-190,gy),(cx-190,gy+24),(cx-102,gy+24),(cx-102,gy)])   # down into the hill
poly([(cx-112,gy-58),(cx-112,gy-84),(cx-100,gy-84),(cx-100,gy-48)])
for (x,y,w,h) in ((cx-7,gy-84,14,30),(cx+62,gy-46,9,18),(cx+92,gy-46,9,18),(cx+122,gy-46,9,18),(cx-168,gy-22,15,13),(cx-128,gy-22,11,13)):
    lit[y:y+h,x:x+w]=1; lit[y:y+h,x+w//2]=.15; lit[y+h//2,x:x+w]=.15
near=trees(0,0,0,0,5); ny_=ground(near,540,26,6,22)
for i,x in enumerate(range(M+610,WW+60,64)):   # a crooked fence
    t=rng.normal(0,.06); b=int(ny_[min(x,WW-1)])+10; h=rng.uniform(64,88)
    cv2.line(near,(x,b),(int(x+math.sin(t)*h),int(b-h)),255,7,cv2.LINE_AA)
for d in(26,52): 
    pts=[(x,int(ny_[min(x,WW-1)]-d+rng.normal(0,3))) for x in range(M+600,WW+60,64)]
    cv2.polylines(near,[np.array(pts,np.int32)],False,255,4,cv2.LINE_AA)
edge=trees(0,0,330,26,8,[M-46,WW-M+26],7)
big=np.zeros((H,WW),np.uint8); rr=np.random.default_rng(21)
for x,l,t,a in((WW-M+6,330,40,-math.pi/2-.10),(M-18,300,34,-math.pi/2+.12)): tree(big,x,H+20,a,l*.82,t,rr,5)

cv2.line(near,(M+640+34,560),(M+640+30,392),255,8,cv2.LINE_AA); cv2.line(near,(M+640+34,398),(M+640-2,404),255,5,cv2.LINE_AA)  # the lantern's post
big=cv2.GaussianBlur(big,(0,0),2.2)


def runs(m):
    a=((m.astype(int)*15+127)//255).ravel(); cut=np.flatnonzero(np.diff(a))+1; at=np.r_[0,cut]; ln=np.diff(np.r_[at,a.size]); out=bytearray()
    for v,n in zip(a[at],ln):
        n=int(n)-1; k=min(n,15); out.append(int(v)|k<<4)
        if k==15:
            n-=15
            while n>=255: out.append(255); n-=255
            out.append(n)
    return bytes(out)


def fit(m,rows,w,h):  # the rows [a, b) of a layer, WW wide, on w x h texels
    c=m[rows[0]:rows[1]]; return cv2.resize(c,(w,h),interpolation=cv2.INTER_AREA if w<c.shape[1] else cv2.INTER_CUBIC)


def main():
    pics=[]
    # a layer over the whole width in two halves (a GameCube texture is at most 1024 wide)
    for m,rows,w,h in ((far,(136,424),2048,408),(mid,(96,480),2048,544),(near,(376,592),2048,304),(big,(0,592),1024,416)):
        if rows[0] and rows[0]<200:  # the highest twigs lose themselves in the haze
            m=(m*np.clip((np.arange(H)[:,None]-rows[0])/64,0,1)).astype(np.uint8)
        t=fit(m,rows,w,h)
        for i in range(0,w,1024 if w>1024 else w): pics.append((4,t[:,i:i+1024]))
    cx0=M+905; pics.append((4,cv2.resize(house[238:458,cx0-212:cx0+172],(768,440),interpolation=cv2.INTER_CUBIC)))
    cl=.6*noise(512,256,(4,3),6,31)+.4*noise(512,256,(6,5),6,32)
    pics.append((8,(np.clip((cl-.30)*1.75,0,1)*255).astype(np.uint8)))
    pics.append((8,(np.clip(noise(256,128,(5,6),5,40)*1.35-.15,0,1)*255).astype(np.uint8)))
    yy,xx=np.mgrid[0:64,0:64]; r=np.hypot(xx-31.5,yy-31.5); mo=np.clip((30.5-r)/1.6,0,1)*(.70+.30*noise(64,64,(4,4),4,9))
    pics.append((8,(mo*255).astype(np.uint8)))
    out=bytearray(b'TSC1'+struct.pack('<I',len(pics)))
    for bits,m in pics:
        d=runs(m) if bits==4 else m.tobytes(); assert bits==8 or len(d)!=m.size
        out+=struct.pack('<HHI',m.shape[1],m.shape[0],len(d))+d; print(bits,m.shape[1],'x',m.shape[0],len(d))
    open(sys.argv[1],'wb').write(out); print(len(out),'bytes')
    if len(sys.argv)>2:
        w=max(m.shape[1] for _,m in pics); cv2.imwrite(sys.argv[2],np.vstack([np.pad(m,((0,4),(0,w-m.shape[1]))) for _,m in pics]))


main()
