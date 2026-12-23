import numpy as np, os, sys
P=os.path.dirname(os.path.abspath(__file__)); SR=48000
KEYS=[21,24,27,30,33,36,39,42,45,48,51,54,57,60,63,66,69,72,75,78,81,84,87,90,93,96,99,102,105,108]
PIANO=os.environ.get('PIANO','') # '' the first grand, or the name of another
if PIANO: KEYS=sorted(int(f.split('_')[0]) for f in os.listdir(f'{P}/ref_{PIANO}'))
VEL={2:25,4:39,6:47,8:58,10:73,12:89,14:105,16:120}
def ref(k,layer,secs=None):
    x=np.load(f'{P}/ref{"_"+PIANO if PIANO else ""}/{k}_{layer}.npy').astype(np.float32)/(8192 if PIANO else 32768)*10**(-9/20)
    return x[:int(secs*SR)] if secs else x
def mod(k,vel,d='mod'): return np.fromfile(f'{P}/{d}/{k}_{vel}.f32','<f4').reshape(-1,2)
def db(x): return 10*np.log10(np.maximum(x,1e-14))
EDGES=[20,45,90,180,355,710,1400,2800,5600,11200,20000]
def bands(x,t,w):
    s=x[int(t*SR):int((t+w)*SR)]
    if len(s)<int(w*SR): s=np.pad(s,((0,int(w*SR)-len(s)),(0,0)))
    h=np.hanning(len(s))[:,None]; S=(np.abs(np.fft.rfft(s*h,axis=0))**2).mean(1)*2/len(s)/ (h**2).sum()
    f=np.fft.rfftfreq(len(s),1/SR)
    return np.array([db(S[(f>=a)&(f<b)].sum()) for a,b in zip(EDGES,EDGES[1:])])
