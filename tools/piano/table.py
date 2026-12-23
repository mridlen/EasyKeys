# makes src/instruments/PianoTable.h: table.py start | table.py step <renderdir>
from partials import *; import pickle; from multiprocessing import Pool
LAYER=14; OUT=sys.argv[-1]; ST=f'{P}/state.pkl'
R=pickle.load(open(f'{P}/ref_{LAYER}.pkl','rb'))
def job(a):
    k,d=a; r=R[(k,LAYER)]; x=mod(k,VEL[LAYER],d); return k,analyse(x,k,fs=track(x,k)[2],secs=min(8.,len(x)/SR))[3]
def write(G,D):
    first=[0]; rows=[]; inh=[]; cents=[]
    good=[k for k in KEYS if k<=93 or k in(99,102)]
    for k in KEYS:
        f0,B,fs,A=R[(k,LAYER)]
        inh.append(B if k in good else float(np.exp(np.interp(k,good,[np.log(R[(g,LAYER)][1]) for g in good]))))
        for n in range(len(fs)):
            code=lambda r:int(np.clip(round(90*np.log10(max(r,1))),0,255))
            rows.append('{ %d, %d, %d, %d }'%(int(np.clip(round(G[k][n]*2),-127,127)),code(A[n,1]*D[k][n,0]),code(A[n,2]*D[k][n,1]),int(np.clip(round(A[n,3]*D[k][n,2]*255),0,200))))
        first.append(len(rows))
    t='''#pragma once

// Made by tools/piano: how each partial of a grand piano sounds, measured on the Salamander Grand Piano by Alexander
// Holm (CC BY 3.0), a Yamaha C5. No recording is in here: only how loud each partial is and how fast it dies.

namespace ek::pianoTable
{
/** For one partial: its loudness beside what the bare model gives, in half decibels; how fast it dies at first and
    later, as 90 * log10 of the decibels in a second; and how much of it is the part that dies slowly, of 255. */
struct Partial { signed char gain; unsigned char fast, slow, share; };

constexpr int numKeys = %d, firstKey = 21, keyStep = 3;
constexpr float inharmonicity[numKeys] { %s };
constexpr int first[numKeys + 1] { %s };
constexpr Partial partials[] {
'''%(len(KEYS),', '.join('%.3ef'%b for b in inh),', '.join(map(str,first)))
    for i in range(0,len(rows),8): t+='    '+', '.join(rows[i:i+8])+',\n'
    open(OUT,'w').write(t+'};\n}\n')
if __name__=='__main__':
    if sys.argv[1]=='start': G={k:np.zeros(len(R[(k,LAYER)][2])) for k in KEYS}; D={k:np.ones((len(G[k]),3)) for k in KEYS}
    else:
        st=pickle.load(open(ST,'rb')); G,D=st if isinstance(st,tuple) else (st,{k:np.ones((len(st[k]),3)) for k in KEYS}); worst=[]; tails=[]
        when=np.array([.02,.1,.25,.5,1,2]); lev=lambda A:A[:,:1]+20*np.log10((1-A[:,3:4])*10**(-A[:,1:2]*when/20)+A[:,3:4]*10**(-A[:,2:3]*when/20)+1e-9)
        with Pool(3) as p:
            for k,A in p.imap(job,[(k,sys.argv[2]) for k in KEYS]):
                r=R[(k,LAYER)][3]; m=min(len(A),len(r)); a,b=A[:m],r[:m]; loud=b[:,0]>r[:,0].max()-45; ok=(a[:,4]>8)&(b[:,4]>8)
                G[k][:m]=np.clip(G[k][:m]+np.clip(b[:,0]-a[:,0],-40,40),-63,63); G[k][m:]=G[k][m-1] if m else 0
                for j in (1,2): D[k][:m,j-1]=np.where(ok,np.clip(D[k][:m,j-1]*np.clip(b[:,j]/a[:,j],.5,2)**.6,.25,3),D[k][:m,j-1])
                two=ok&(a[:,3]>0)&(b[:,3]>0); D[k][:m,2]=np.where(two,np.clip(D[k][:m,2]*np.clip(b[:,3]/np.maximum(a[:,3],.005),.33,3)**.6,.25,4),D[k][:m,2])
                worst.append(np.abs(b[loud,0]-a[loud,0]).mean()); e=(lev(a)-lev(b))[loud&ok]; e=e*(lev(b)[loud&ok]>-90); tails.append(np.abs(e).mean(0) if len(e) else np.zeros(6))
        print('start levels off by %.1f dB; off by, at'%np.mean(worst),' '.join('%.2fs: %.1f'%z for z in zip(when,np.mean(tails,0))),' treble', ' '.join('%.1f'%v for v in np.mean(tails[-10:],0)))
    pickle.dump((G,D),open(ST,'wb')); write(G,D)
