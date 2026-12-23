from common import *
from partials import *; import pickle
# what is left when the partials' neighbourhoods are taken out, as density scaled back to whole bands
R=pickle.load(open(f'{P}/ref_14.pkl','rb'))
def left(x,k,t,w,fs):
    s=x[int(t*SR):int((t+w)*SR)]; N=1<<14; h=np.hanning(len(s))[:,None]; S=(np.abs(np.fft.rfft(s*h,N,axis=0))**2).mean(1)*2/N/(h**2).mean()/len(s)*1.0
    f=np.fft.rfftfreq(N,1/SR); ok=np.ones(len(f),bool); half=2.2/w
    for p in fs: ok&=np.abs(f-p)>half
    o=[]
    for a,b in zip(EDGES,EDGES[1:]):
        m=(f>=a)&(f<b); g=m&ok; o.append(db(S[g].mean()*m.sum()) if g.sum()>=2 else np.nan)
    return np.array(o)
src=sys.argv[1]
print(src,'bands',EDGES[:-1])
for k in ([48,60,72,84,90,96,102,108] if len(sys.argv)<3 else []):
    for l in ([14] if k!=96 else [2,6,10,14,16]):
        x=ref(k,l) if src=='ref' else mod(k,VEL[l],src); fs=R[(k,14)][2]
        for t,w in [(0,.03),(.03,.04),(.07,.06),(.15,.1),(.3,.1)]:
            if len(sys.argv)<3: print(k,l,'%.2f'%t,' '.join('   .' if np.isnan(v) else '%4.0f'%v for v in left(x,k,t,w,fs)))
if len(sys.argv)>2:
    print('model minus recording')
    for t,w in [(0,.03),(.03,.04),(.07,.06),(.15,.1)]:
        d=[]
        for k in [int(v) for v in sys.argv[2].split(',')]:
            fs=R[(k,14)][2]; e=left(mod(k,105,src),k,t,w,fs)-left(ref(k,14),k,t,w,fs); d.append(e); print(k,'%.2f'%t,' '.join('   .' if np.isnan(v) else '%4.0f'%v for v in e))
        print('mean    ',' '.join('%4.0f'%v for v in np.nanmean(d,0)))
