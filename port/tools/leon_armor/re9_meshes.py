from rd import *
import skin_hair_fbx as H, pickle
m=H.meshes(H.load_fbx('/tmp/rv4/model.fbx'))
m={n:(v[0] if isinstance(v,list) else v) for n,v in m.items()}
for n,v in m.items(): print(n,len(v[1]),np.round(v[0].min(0)),np.round(v[0].max(0)))
pickle.dump(m,open('/tmp/rq/m4.pkl','wb'))
