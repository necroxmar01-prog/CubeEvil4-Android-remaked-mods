#!/usr/bin/env python3
"""Fine hairs for a mod's hair cards (DevJunior, 21.12.2026: the hair looked different from the remake's, thick strands).

    skin_hair_strands.py MASK.png COLOUR.png OUT_MASK.png OUT_COLOUR.png

The mask's few thick strands become many thin hairs inside each card's own outline, ending in locks; the colour keeps
its shade along the card, its clumps are calmed and single hairs drawn in. For skin_head_swap.py --hair-alpha and
--hair-colour (with --hair-grow 0 and --hair-normals 0.9). Mod files never go into the repository."""
import argparse

import cv2
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter as gf
from scipy.ndimage import gaussian_filter1d as g1


def mask(src, dst):
    im=np.asarray(Image.open(src).convert('RGB'))[...,0]>127
    H,W=im.shape; K=4; rng=np.random.default_rng(5)
    big=np.zeros((H*K,W*K),np.uint8)
    cols=im.any(0); isl=[]; s=None
    for x in range(W+1):
        on=x<W and cols[x]
        if on and s is None: s=x
        if not on and s is not None:
            if x-s>6: isl.append((s,x))
            s=None
    for n,(a,b) in enumerate(isl):
        m=im[:,a:b]; ys=np.where(m.any(1))[0]; y0,y1=ys[0],ys[-1]
        L=np.array([np.where(m[y])[0][0] if m[y].any() else np.nan for y in range(y0,y1+1)],float)+a
        R=np.array([np.where(m[y])[0][-1]+1 if m[y].any() else np.nan for y in range(y0,y1+1)],float)+a
        i=np.arange(len(L)); ok=~np.isnan(L); L=g1(np.interp(i,i[ok],L[ok]),14); R=g1(np.interp(i,i[ok],R[ok]),14)
        # the full width reaches up to where the outline is still wide; hairs end at different heights over the last third
        q=R-L; f=int(np.argmax(q>.62*np.median(q))); sl=lambda v:(v[f+25]-v[f])/25.0; e=np.arange(f)-f
        cL,cR=np.clip([sl(L),sl(R)],-.25,.25); mv=(cL+cR)/2; L[:f]=L[f]+(mv+.06)*e; R[:f]=R[f]+(mv-.06)*e
        wid=np.median(R-L); full=wid>40
        N=int(wid/ (1.15 if full else 1.45)); h=y1-y0
        for k in range(N):
            t=(k+rng.uniform(.1,.9))/N
            # hairs come in locks of about a dozen that end together
            lock=int(t*max(3,wid/13)); lr=np.random.default_rng(100*n+lock)
            tip=lr.uniform(.0,.20)+rng.exponential(.045)+.10*abs(2*t-1)**2
            root=rng.uniform(0,.03)
            yy=np.arange(y0+tip*h,y1-root*h,2.0); u=(yy-y0)
            tt=t+ .018*np.sin(yy/ rng.uniform(40,90)+rng.uniform(0,6))
            # towards the tip the lock closes on its middle
            mid=(lock+.5)/max(3,wid/13); c=np.clip(1-(yy-yy[0])/(0.22*h),0,1)**1.6
            tt=tt*(1-.55*c)+mid*.55*c
            x=np.interp(u,i,L)*(1-tt)+np.interp(u,i,R)*tt
            w=np.clip((yy-yy[0])/(0.10*h),.25,1)*(rng.uniform(1.6,2.7) if n<2 else rng.uniform(1.3,2.1))
            for q in range(len(yy)-1):
                cv2.line(big,(int(x[q]*K),int(yy[q]*K)),(int(x[q+1]*K),int(yy[q+1]*K)),255,max(1,int(round(w[q]*K))),cv2.LINE_AA)
    out=cv2.resize(big,(W,H),interpolation=cv2.INTER_AREA)
    Image.fromarray(out).save(dst)



def colour(src, dst):
    a=np.asarray(Image.open(src).convert('RGB'),float); H,W,_=a.shape; rng=np.random.default_rng(3)
    on=a.mean(2)>8; f=np.argmax(on.any(1)); a[:f]=a[f+4]
    L=a.mean(2); base=gf(L,(40,30)); fine=L-gf(L,(6,5))
    n1=gf(rng.normal(size=(H,W)),(45,.55)); n1/=n1.std(); n2=gf(rng.normal(size=(H,W)),(70,2.6)); n2/=n2.std()
    prof=base.mean(1,keepdims=True); prof=prof.mean()*(prof/prof.mean())**1.3; base=.6*prof+.4*base
    y=np.clip(base+.5*(L-gf(L,(12,12)))+.6*fine,1,255)*np.exp(.18*n1+.17*n2)
    hue=gf(a,(20,20,0)); hue/=hue.mean(2,keepdims=True)
    Image.fromarray(np.clip(y[...,None]*hue,9,255).astype(np.uint8)).save(dst)



if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for x in ("mask", "colour", "out_mask", "out_colour"):
        ap.add_argument(x)
    a = ap.parse_args()
    mask(a.mask, a.out_mask)
    colour(a.colour, a.out_colour)
