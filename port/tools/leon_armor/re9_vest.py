"""RE9 Leon's tactical vest, holster and shell loops (the full meshes of "Leon No Jacket.blend") on Leon's body: placed on his skeleton."""
from rd import *
import skin_hair_fbx as H, json, pickle
fbx=pickle.load(open('/tmp/rq/m4.pkl','rb')); R4='/tmp/rv4/ch0100_40_00_'
bind={k:np.array([v[0],v[2],-v[1]])*1000. for k,v in json.load(open('/tmp/rv4/bones.json')).items()}
_,Ec=load('/tmp/lro/c08.drs'); s_,t_=H.place(fbx,Ec[2]); _,mv=B.body_move(bind,s_,t_,Ec[0])
def tx(n,size): return B.outfit_texture('%s%s_ALBD.tga,%s%s_ACOT.tga,%s%s_NRMR.tga@%d'%((R4,n)*3+(size,)))
TX={'vest':tx('TacticalVest',1024),'hol':tx('RequiemHolster',512),'prop':tx('Props',512)}
GR={'vest':['Set00_TacticalVest_Cloth1_Mat','Set00_TacticalVest_Cloth2_Mat','Set00_TacticalVest_Plastic_Mat','Set00_TacticalVest_MagicTape_Mat'],'hol':['Set00_RequiemHolster_Body_Mat','Set00_RequiemHolster_Metal_Mat'],'prop':['Set00_BH_Carbon_Mat','Set00_BH_MagicTape_Mat','Set00_BH_Cloth_Mat','Set00_RequiemBullet_Mat']}
def piece(n):
    P,tr,N,T=fbx[n]; return mv(P*s_+t_),N,T,tr
if __name__=='__main__':
    s=[]
    for g,ns in GR.items():
        im=np.ascontiguousarray(np.array(TX[g]))
        for n in ns: P,N,T,tr=piece(n); s.append((P[tr[:,:,0]],N[tr[:,:,1]],T[tr[:,:,2]],im,(0,99),None))
    r=[]
    for c in (1,-1): r.append(np.hstack([np.array(draw(s,y,at=(0,1370,0),h=520,size=(560,560),cull=c)) for y in(0,1,-1,3.1416)]))
    Image.fromarray(np.vstack(r)).save('/tmp/rj/w/rq.png')
