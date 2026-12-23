# makes src/instruments/PianoTable.h: table.py start | table.py step <renderdir>
from partials import *; import pickle; from multiprocessing import Pool
LAYER=14; OUT=sys.argv[-1]; ST=f'{P}/state{PIANO}.pkl'
R=pickle.load(open(f'{P}/ref{PIANO}_{LAYER}.pkl','rb'))
def job(a):
    k,d=a; r=R[(k,LAYER)]; x=mod(k,VEL[LAYER],d); return k,analyse(x,k,fs=track(x,k)[2],secs=min(8.,len(x)/SR))[3]
def rows_of(G,D):
    first=[0]; rows=[]; inh=[]
    lb=np.array([np.log(R[(k,LAYER)][1]) for k in KEYS]); same=np.array([abs(R[(k,LAYER)][1]/model_B(k)-1)<1e-3 for k in KEYS]) # those not found
    trend=np.poly1d(np.polyfit(np.array(KEYS)[~same],lb[~same],5)); off=np.abs(lb-trend(np.array(KEYS)))>.35; ok=~same&~off
    B=np.exp(np.interp(KEYS,np.array(KEYS)[ok],lb[ok]))
    for q,k in enumerate(KEYS):
        f0,_,fs,A=R[(k,LAYER)]; inh.append(B[q])
        for n in range(len(fs)):
            code=lambda r:int(np.clip(round(90*np.log10(max(r,1))),0,255))
            rows.append('{ %d, %d, %d, %d }'%(int(np.clip(round(G[k][n]*2),-127,127)),code(min(A[n,1]*D[k][n,0],350)),code(A[n,2]*D[k][n,1]),int(np.clip(round(A[n,3]*D[k][n,2]*255),0,200))))
        first.append(len(rows))
    return dict(keys=KEYS,inh=inh,first=first,rows=rows)
def write(G,D):
    pickle.dump(rows_of(G,D),open(f'{P}/rows{PIANO}.pkl','wb')); t=HEAD; names=[('grand',''),('stage','steinway'),('upright','knight')]
    for nm,p in names:
        f=f'{P}/rows{p}.pkl'
        if not os.path.exists(f): f=f'{P}/rows.pkl'
        d=pickle.load(open(f,'rb'))
        t+='constexpr int %sKeys[] { %s };\nconstexpr float %sInharmonicity[] { %s };\nconstexpr int %sFirst[] { %s };\nconstexpr Partial %sPartials[] {\n'%(nm,', '.join(map(str,d['keys'])),nm,', '.join('%.3ef'%b for b in d['inh']),nm,', '.join(map(str,d['first'])),nm)
        for i in range(0,len(d['rows']),8): t+='    '+', '.join(d['rows'][i:i+8])+',\n'
        t+='};\n\n'
    t+='struct Piano { int numKeys; const int* keys; const float* inharmonicity; const int* first; const Partial* partials; };\nconstexpr Piano pianos[] {\n'
    for nm,_ in names: t+='    { (int) std::size (%sKeys), %sKeys, %sInharmonicity, %sFirst, %sPartials },\n'%((nm,)*5)
    open(OUT,'w').write(t+'};\n}\n')
HEAD="""#pragma once

#include <iterator>

// Made by tools/piano: how each partial of three pianos sounds, measured on recordings. The grand is the Salamander Grand
// Piano by Alexander Holm (CC BY 3.0), a Yamaha C5; the stage grand, a Steinway B, and the upright, a Knight, are from the
// Versilian Community Sample Library (CC0). No recording is in here: only how loud each partial is and how fast it dies.

namespace ek::pianoTable
{
/** For one partial: its loudness beside what the bare model gives, in half decibels; how fast it dies at first and
    later, as 90 * log10 of the decibels in a second; and how much of it is the part that dies slowly, of 255. */
struct Partial { signed char gain; unsigned char fast, slow, share; };

"""
if __name__=='__main__':
    if sys.argv[1]=='start': G={k:np.zeros(len(R[(k,LAYER)][2])) for k in KEYS}; D={k:np.ones((len(G[k]),3)) for k in KEYS}
    else:
        st=pickle.load(open(ST,'rb')); G,D=st if isinstance(st,tuple) else (st,{k:np.ones((len(st[k]),3)) for k in KEYS}); worst=[]; tails=[]
        when=np.array([.02,.1,.25,.5,1,2]); lev=lambda A:A[:,:1]+20*np.log10((1-A[:,3:4])*10**(-A[:,1:2]*when/20)+A[:,3:4]*10**(-A[:,2:3]*when/20)+1e-9)
        with Pool(3) as p:
            for k,A in p.imap(job,[(k,sys.argv[2]) for k in KEYS]):
                r=R[(k,LAYER)][3]; m=min(len(A),len(r)); a,b=A[:m],r[:m]; loud=b[:,0]>r[:,0].max()-45; ok=(a[:,4]>8)&(b[:,4]>8)
                G[k][:m]=np.clip(G[k][:m]+np.clip(b[:,0]-a[:,0],-40,40),-63,63); G[k][m:]=G[k][m-1] if m else 0
                nb=np.array([np.median(G[k][max(0,i-3):i+4]) for i in range(len(G[k]))]); G[k]=np.minimum(np.minimum(G[k],nb+9),24) # one that stands out is a slip of the measuring, and would be a click
                for j in (1,2): D[k][:m,j-1]=np.where(ok,np.clip(D[k][:m,j-1]*np.clip(b[:,j]/a[:,j],.5,2)**.6,.25,3),D[k][:m,j-1])
                two=ok&(a[:,3]>0)&(b[:,3]>0); D[k][:m,2]=np.where(two,np.clip(D[k][:m,2]*np.clip(b[:,3]/np.maximum(a[:,3],.005),.33,3)**.6,.25,4),D[k][:m,2])
                worst.append(np.abs(b[loud,0]-a[loud,0]).mean()); e=(lev(a)-lev(b))[loud&ok]; e=e*(lev(b)[loud&ok]>-90); tails.append(np.abs(e).mean(0) if len(e) else np.zeros(6))
        print('start levels off by %.1f dB; off by, at'%np.mean(worst),' '.join('%.2fs: %.1f'%z for z in zip(when,np.mean(tails,0))),' last keys', ' '.join('%.1f'%v for v in np.mean(tails[-10:],0)))
    pickle.dump((G,D),open(ST,'wb')); write(G,D)
