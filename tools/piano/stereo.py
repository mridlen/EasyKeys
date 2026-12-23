from common import *
import pickle
def st(x,t,w,fs):
    s=x[int(t*SR):int((t+w)*SR)]; h=np.hanning(len(s))[:,None]; S=np.fft.rfft(s*h,1<<16,axis=0); df=SR/(1<<16); o=[]
    for f in fs:
        i=int(f/df); q=i-6+int(np.argmax(np.abs(S[i-6:i+7]).sum(1))); o.append((20*np.log10(abs(S[q,1])/abs(S[q,0])),np.degrees(np.angle(S[q,1]/S[q,0]))))
    return np.array(o)
R=pickle.load(open(f'{P}/ref_14.pkl','rb'))
print('right minus left dB, spread of that over partials, spread of phase; correlation of L and R; first 12 partials')
for k in KEYS[::3]:
    fs=R[(k,14)][2][:12]; r=[]
    for x in (ref(k,14),mod(k,105,sys.argv[1])):
        a=st(x,.05,.6,fs); s=x[2400:2400+28800]; r.append('%5.1f dB +-%4.1f  phase +-%3.0f  corr %5.2f'%(np.median(a[:,0]),a[:,0].std(),np.sqrt((a[:,1]**2).mean()),np.corrcoef(s.T)[0,1]))
    print(k,'rec',r[0],'| mod',r[1])
