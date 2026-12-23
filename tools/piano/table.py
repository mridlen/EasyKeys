# makes src/instruments/PianoTable.h: table.py start | table.py step <renderdir>
from partials import *; import pickle; from multiprocessing import Pool
LAYER=14; OUT=sys.argv[-1]; ST=f'{P}/state.pkl'
R=pickle.load(open(f'{P}/ref_{LAYER}.pkl','rb'))
def job(a):
    k,d=a; r=R[(k,LAYER)]; x=mod(k,VEL[LAYER],d); return k,analyse(x,k,fs=track(x,k)[2],secs=min(8.,len(x)/SR))[3]
def write(G):
    first=[0]; rows=[]; inh=[]; cents=[]
    good=[k for k in KEYS if k<=93 or k in(99,102)]
    for k in KEYS:
        f0,B,fs,A=R[(k,LAYER)]
        inh.append(B if k in good else float(np.exp(np.interp(k,good,[np.log(R[(g,LAYER)][1]) for g in good]))))
        for n in range(len(fs)):
            code=lambda r:int(np.clip(round(90*np.log10(max(r,1))),0,255))
            rows.append('{ %d, %d, %d, %d }'%(int(np.clip(round(G[k][n]*2),-127,127)),code(A[n,1]),code(A[n,2]),int(round(A[n,3]*255))))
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
    if sys.argv[1]=='start': G={k:np.zeros(len(R[(k,LAYER)][2])) for k in KEYS}
    else:
        G=pickle.load(open(ST,'rb')); worst=[]
        with Pool(3) as p:
            for k,A in p.imap(job,[(k,sys.argv[2]) for k in KEYS]):
                ref_=R[(k,LAYER)][3]; m=min(len(A),len(ref_)); d=ref_[:m,0]-A[:m,0]; loud=ref_[:m,0]>ref_[:,0].max()-45
                G[k][:m]=np.clip(G[k][:m]+np.clip(d,-40,40),-63,63); G[k][m:]=G[k][m-1] if m else 0; worst.append((k,round(float(np.abs(d[loud]).mean()),1)))
        print('mean error of the loud partials, dB:',worst)
    pickle.dump(G,open(ST,'wb')); write(G)
