"""The shoulder pads' texture (RE9 look: dark grained leather over a hard shell, stitched rim, worn edges); 512 x 512."""
import numpy as np, cv2
from PIL import Image
rng=np.random.default_rng(9); S=512; yy,xx=np.mgrid[0:S,0:S].astype(np.float32); im=np.zeros((S,S,3),np.float32); im[:]=(34,33,32)
n=lambda s,a: cv2.GaussianBlur(rng.normal(0,1,(S,S)).astype(np.float32),(0,0),s)*a
# pad: 0..383 x 0..383
W=384; x,y=xx/W,yy/W; e=np.minimum(np.minimum(xx,W-1-xx),np.minimum(yy,W-1-yy))
grain=n(1.6,16); g=np.clip(grain,-8,8)
L=36+g*.9+n(20,150)
for c in (.30,.52,.74):  # moulded ribs across the shell
    d=(y-c-.05*np.cos((x-.5)*3.1))*W; L+=16*np.exp(-((d+4)/3.)**2)-22*np.exp(-(d/3.2)**2)
L=np.where(e<26,L*.72,L); L+=26*np.exp(-((e-29)/3.)**2)-16*np.exp(-((e-24)/2.5)**2)
st=(np.abs(e-13)<1.6)&(((xx+yy)//8)%2==0); L=np.where(st,74,L)
wear=np.clip(n(7,60)+n(2,9)-6,0,30)*np.clip(1-np.abs(e-30)/22,0,1); L+=wear*1.3
scr=np.zeros((S,S),np.float32)
for _ in range(26):
    a=rng.uniform(40,340,2); d=rng.normal(0,22,2); cv2.line(scr,tuple(int(v) for v in a),tuple(int(v) for v in a+d),float(rng.uniform(6,20)),1,cv2.LINE_AA)
L+=scr; m=(xx<W)&(yy<W); im[m]=(L[...,None]*np.array([1.,.985,.96]))[m]
# webbing 0..511 x 392..440, rim 392.., steel, rubber
w=(yy>=392)&(yy<440); v=30+10*np.sin(xx*1.05)+6*((yy//4)%2); v=np.where((yy<397)|(yy>434),v*.6,v); im[w]=v[w][:,None]
b=(xx>=392)&(yy<120); im[b]=(24,24,24); 
b=(xx>=392)&(yy>=128)&(yy<250); im[b]=((56+n(3,14))[...,None]*np.array([1,1,1.02]))[b]
b=(xx>=392)&(yy>=258)&(yy<384); im[b]=((70+n(2,10))[...,None]*np.array([1.,.72,.48]))[b]
b=(yy>=448)&(xx<120); im[b]=((52+n(3,16))[...,None]*np.array([.86,1.,.62]))[b]   # flash grenade: olive, its yellow band
b=(yy>=448)&(xx>=128)&(xx<248); im[b]=((150+n(3,20))[...,None]*np.array([1.,.86,.22]))[b]
k=(yy>=448)&(xx>=256); kn=30+9*np.sin((xx+3*((yy//6)%2))*1.4)+5*np.sin(yy*1.05); im[k]=kn[k][:,None]  # knitted elbow sleeve
Image.fromarray(np.clip(im,6,190).astype(np.uint8)).save('atlas2.png')
