#!/usr/bin/env python3
# Usage: skin_face_swap.py SKIN.drs OUT.drs SOURCE_FACE.png NEW_FACE.png [TEXTURE_INDEX]; RAW=1: the new face as its mod paints it. Skins and mod files never go into the repository.
# the face texture of a skin (entry 3 image 5, the Remake face's UV layout) from another Remake face albedo: the skin's
# own retouching (lighting, tone) carried over as a smooth ratio to the face it was made from; its hair/scalp kept
import sys,struct; sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import numpy as np, uhd_skin_convert as U, skin_graft as G
from PIL import Image, ImageFilter
from pathlib import Path
skin,out,src,new=sys.argv[1:5]; idx=int(sys.argv[5]) if len(sys.argv)>5 else 5
arc=U.Archive(open(skin,'rb').read(),'>'); ents=[arc.entry(i) for i in range(len(arc.offsets))]
imgs=G.tpl_images(ents[3]); hdr,data=imgs[idx]; h,w,f=struct.unpack_from('>HHI',hdr)
cur=np.asarray(U.decode_gx(h,w,f,data)).astype(np.float64)[:,:,:3]
def load(p): return np.asarray(Image.open(p).convert('RGB').resize((w,h),Image.LANCZOS)).astype(np.float64)
s0,s1=load(src),load(new)
def blur(a,r=24): return np.asarray(Image.fromarray(np.clip(a,0,255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(r))).astype(np.float64)
ratio=np.clip((blur(cur)+4)/(blur(s0)+4),0.4,2.5)
import os
face=np.clip(s1 if os.environ.get('RAW') else s1*ratio,0,255)  # RAW: the new face's own colours, as its mod shows them
# the skin's hair and painted scalp: where the skin's texture is far from what its source face gives there (painted)
d=np.abs(cur-np.clip(s0*ratio,0,255)).mean(2)
mask=np.clip((d-18)/20,0,1)
mask=np.asarray(Image.fromarray((mask*255).astype(np.uint8)).filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(3))).astype(np.float64)/255
res=face*(1-mask[:,:,None])+cur*mask[:,:,None]
Image.fromarray(res.astype(np.uint8)).save(Path(out).with_suffix('.png'))
Image.fromarray((mask*255).astype(np.uint8)).save(Path(out).with_suffix('.mask.png'))
img=Image.fromarray(res.astype(np.uint8)).convert('RGBA')
imgs[idx]=G.encode_image(img,hdr)
ents[3]=G.build_tpl(imgs)
body=U.build_body(ents,arc.types); Path(out).write_bytes(U.build_archive(arc,body)); print(out,len(body),'kept painted texels %.1f%%'%(100*(mask>0.5).mean()))
