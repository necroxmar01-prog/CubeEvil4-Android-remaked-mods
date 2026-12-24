import cairocffi as C, numpy as np, cv2
S=1024; K=1
sf=C.ImageSurface(C.FORMAT_ARGB32,S,S); c=C.Context(sf); rng=np.random.default_rng(4)
def rect(x,y,w,h,col,a=1): c.set_source_rgba(*[v/255 for v in col],a); c.rectangle(x,y,w,h); c.fill()
def rr(x,y,w,h,r): 
    c.new_sub_path(); 
    for cx,cy,a in((x+w-r,y+r,-1.5708),(x+w-r,y+h-r,0),(x+r,y+h-r,1.5708),(x+r,y+r,3.1416)): c.arc(cx,cy,r,a,a+1.5708)
    c.close_path()
def stitch(path,col=(120,30,37),w=2.2,d=(7,4)):
    c.set_line_width(w); c.set_dash(d); c.set_source_rgb(*[v/255 for v in col]); c.move_to(*path[0]); [c.line_to(*p) for p in path[1:]]; c.stroke(); c.set_dash([])
def slot(x,y,w,h):
    c.set_source_rgb(.02,.02,.022); rr(x,y,w,h,min(w,h)/2); c.fill(); c.set_source_rgba(1,1,1,.16); c.set_line_width(1.4); rr(x-1,y+1,w+2,h+1,min(w+2,h+1)/2); c.stroke()
def rivet(x,y,r=8):
    g=C.RadialGradient(x-r*.3,y-r*.4,1,x,y,r); g.add_color_stop_rgb(0,.78,.79,.8); g.add_color_stop_rgb(1,.22,.23,.24); c.set_source(g); c.arc(x,y,r,0,7); c.fill()
    c.set_source_rgb(.08,.08,.09); c.arc(x,y,r*.35,0,7); c.fill()
rect(0,0,S,S,(24,26,24))
BURG=(66,17,24); LEA=(32,34,32)
# strap, along x
rect(0,0,1024,150,LEA); rect(0,0,1024,13,BURG); rect(0,137,1024,13,BURG)
for y in (20,130): stitch([(0,y),(1024,y)])
for x in range(40,1000,92):
    for y in (46,95): slot(x,y,56,10)
# carbon
yy,xx=np.mgrid[0:400,0:480]; 
# panel
px,py,pw,ph=490,160,400,400
rect(px,py,pw,ph,LEA); stitch([(px+14,py+12),(px+pw-14,py+12),(px+pw-14,py+ph-12),(px+14,py+ph-12),(px+14,py+12)],w=2.6)
for r in range(4):
    for k in range(4): slot(px+40+k*86,py+88+r*56,58,11)
for x in (px+60,px+pw-60): rivet(x,py+ph-70,8)
def web(x,y,w,h,col):
    rect(x,y,w,h,col)
    for i in range(0,w,6): rect(x+i,y,2,h,(0,0,0),.25)
    for j in range(0,h,8): rect(x,y+j,w,2,(255,255,255),.07); rect(x,y+j+4,w,2,(0,0,0),.22)
    rect(x,y,w,4,(0,0,0),.35); rect(x,y+h-4,w,4,(0,0,0),.35)
web(0,570,512,60,(50,52,50)); web(0,640,512,60,(68,17,25))
rect(0,710,512,200,LEA); stitch([(12,722),(500,722),(500,898),(12,898),(12,722)],w=2.6)
rect(900,160,124,120,(74,17,26)); rect(900,290,124,120,(74,77,81)); rect(900,420,124,120,(24,26,24))
# magazine pouch
rect(520,570,240,330,(44,46,47)); web(520,650,240,40,(58,60,60)); web(520,770,240,40,(58,60,60))
rect(520,570,240,52,(74,78,82)); rect(520,618,240,6,(10,10,11)); stitch([(530,640),(750,640)],w=2); stitch([(530,884),(750,884)],w=2)
rect(520,570,14,330,(0,0,0),.4); rect(746,570,14,330,(0,0,0),.4)
# loops
web(770,570,250,330,(52,53,54))
buf=np.frombuffer(sf.get_data(),np.uint8).reshape(S,S,4)[...,:3][...,::-1].astype(np.float32).copy()
# carbon weave: 2x2 twill, tows 14 px
t=9; u=(xx//t).astype(int); v=(yy//t).astype(int); warp=((u+v)%4)<2
fx=(xx%t)/t; fy=(yy%t)/t; across=np.where(warp,fx,fy); sh=np.where(warp,.95,.55)*(.55+.6*np.sin(np.pi*across)); fib=1+.1*np.sin(np.where(warp,xx,yy)*2.4)
base=30+48*(sh-.35)*fib; carb=np.dstack([base,base*1.01,base*1.03])
e=np.minimum(np.minimum(xx,479-xx),np.minimum(yy,399-yy)); carb*=np.where(e<26,.62,1)[...,None]; carb[(e>=26)&(e<30)]=18
carb[(e>=12)&(e<15)&(((xx+yy)//7)%2==0)]=(120,122,118)
buf[160:560,0:480]=np.clip(carb,8,170)
# grain and wear on cloth/leather, not on the carbon
n=rng.normal(0,1,(S,S)).astype(np.float32); g=cv2.GaussianBlur(n,(0,0),1.1)*4+cv2.GaussianBlur(n,(0,0),14)*30; g[160:560,0:480]*=.35
buf=np.clip(buf*(1+g[...,None]/90),0,255).astype(np.uint8)
from PIL import Image; Image.fromarray(buf).save('atlas.png')
