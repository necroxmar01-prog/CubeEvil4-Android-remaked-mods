from rd import *
import re9_vest as rq
R5='/tmp/rv4/ch0100_50_00_'
def tx(n,s): return B.outfit_texture('%s%s_ALBD.tga,%s%s_ACOT.tga,%s%s_NRMR.tga@%d'%((R5,n)*3+(s,)))
BT_=['Set00_Belt_Metal_Mat','Set00_Belt_Cloth1_Mat','Set00_Belt_Cloth2_Mat','Set00_Belt_Cloth3_Mat','Set00_Belt_Cloth4_Mat','Set00_Belt_Plastic_Mat','Set00_Belt_Carbon_Mat','Set00_Belt_Rubber_Mat']; PB=['Light_Plastic_Mat','Light_Metal_Mat','PushDaggerKnifeSheath_Mat']
if __name__=='__main__':
    im={'b':np.ascontiguousarray(np.array(tx('Props',512))),'p':np.ascontiguousarray(np.array(tx('Props_B',256)))}
    s=[]
    for k,ns in (('b',BT_),('p',PB)):
        for n in ns: P,N,T,tr=rq.piece(n); s.append((P[tr[:,:,0]],N[tr[:,:,1]],T[tr[:,:,2]],im[k],(0,99),None)); print(n,len(tr),P.min(0).round(),P.max(0).round())
    a,E=load('/tmp/rq/v1.drs'); o=[q for q in soup(E,[0]) if q[4][1] in(5,12,13,14,15)]; al=[q for q in soup(E,[0])]
    f=lambda x: np.hstack([np.array(draw(x,y,at=(0,1060,0),h=420,size=(560,480))) for y in(0,1,-1,3.1416)])
    Image.fromarray(np.vstack([f(s),f(s+o),f(al)])).save('bl.png')
    q=[x for x in soup(E,[0]) if x[4][1]==6]; print([ (x[0].min((0,1)).round(),x[0].max((0,1)).round()) for x in q])
