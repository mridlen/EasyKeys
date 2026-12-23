from common import *
def model_B(k): return float(np.exp(np.interp(k,[21,36,48,60,84,108],np.log([2.8e-4,1e-4,1.4e-4,3.6e-4,3.4e-3,1.7e-2]))))
def track(x,k,most=96):
    """where each partial is: f0, B, and the peaks that were found"""
    f1=440*2**((k-69)/12); N=1<<16; a=int(.04*SR); s=x[a:a+N].mean(1); w=np.hanning(len(s)); S=np.abs(np.fft.rfft(s*w,2*N)); df=SR/(2*N)
    B=model_B(k); f0=f1/np.sqrt(1+B); ns=[];fs=[]; ws=[]
    for n in range(1,most+1):
        p=n*f0*np.sqrt(1+B*n*n)
        if p>11500: break
        wide=max(6,min(f1*.35,p*.02 if n<4 else f1*.3)); i,j=int((p-wide)/df),int((p+wide)/df); i=max(i,1)
        q=i+int(np.argmax(S[i:j])); med=np.median(S[i:j])
        if S[q]>6*med:
            ns.append(n);fs.append(q*df);ws.append(1.0)
            if len(ns)>=3:
                nn=np.array(ns,float);y=(np.array(fs)/nn)**2; A=np.stack([np.ones_like(nn),nn*nn],1); W=np.ones(len(nn))
                for _ in range(4):
                    c=np.linalg.lstsq(A*W[:,None],y*W,rcond=None)[0]; r=np.abs(A@c-y)/y; W=1/(1+(r/ (np.median(r)*2+1e-6))**2)
                if c[0]>0 and 0<c[1]/c[0]<.06: f0,B=np.sqrt(c[0]),c[1]/c[0]
    out=[]; found=dict(zip(ns,fs))
    for n in range(1,most+1):
        p=n*f0*np.sqrt(1+B*n*n)
        if p>11500: break
        g=found.get(n,p); out.append(g if abs(g-p)<.12*f1 else p)
    return f0,B,np.array(out)
def envelopes(x,k,fs,secs):
    f1=440*2**((k-69)/12); L=int(SR*max(.012,2.6/f1)); hop=max(L//4,int(.004*SR)); y=x[:int(secs*SR)]; y=np.pad(y,((L//2,L),(0,0)))
    st=np.arange(0,len(y)-L,hop); t=st/SR; w=np.hanning(L); w/=w.sum()/2; tt=np.arange(L)/SR
    F=np.concatenate([fs,fs+f1/2]); K=np.exp(-2j*np.pi*F[:,None]*tt)*w; E=np.zeros((len(F),len(st)))
    for a in range(0,len(st),256):
        i=st[a:a+256][:,None]+np.arange(L); 
        for c in range(2): E[:,a:a+256]+=np.abs(K@y[i,c].T)**2/2
    m=len(fs); return t,E[:m],E[m:],L/SR
R=np.geomspace(1.0,400,42)
CAND=[(R[i],R[i],0.) for i in range(len(R))]+[(R[i],R[j],q) for i in range(len(R)) for j in range(i-2) for q in (.01,.03,.06,.12,.22,.4,.65)]
CA=np.array(CAND)
def model(t): 
    a=10**(-CA[:,:1]*t/20); b=10**(-CA[:,1:2]*t/20); q=CA[:,2:3]; return 20*np.log10(np.maximum((1-q)*a+q*b,1e-12))
def fits(t,E,F,L):
    """for every partial: level at the start in dB, two decay rates in dB/s, how much of it is the slow part, and points used"""
    use=t>=L*.6; t=t[use];E=E[:,use];F=F[:,use]; M=model(t).astype(np.float32); W0=1/np.sqrt(.05+t); W0*=np.gradient(t); out=[]
    for y,fl in zip(E,F):
        quiet=np.median(fl[-max(5,len(fl)//5):])*4+1e-13; bad=np.flatnonzero(y[3:]<=quiet); k=int(bad[0])+3 if len(bad) else len(y)
        if y[:3].max()<=quiet or k<5: out.append((float(db(y[:5].max())),60.,60.,0.,0)); continue
        w=np.where(np.arange(len(y))<k,W0,0); w=w/w.sum(); ly=db(y); wl=(w*ly).sum()
        mm=M@w; g=wl-mm; e2=(w*ly*ly).sum()+(M*M)@w+g*g-2*(M@(w*ly))+2*g*mm-2*g*wl
        c=int(np.argmin(e2)); out.append((g[c],)+CAND[c]+(k,))
    return np.array(out)
def analyse(x,k,most=96,secs=8.,fs=None):
    f0=B=0
    if fs is None: f0,B,fs=track(x,k,most)
    t,e,fl,L=envelopes(x,k,fs,secs); ix=np.unique(np.concatenate([np.arange(min(40,len(t))),np.linspace(0,len(t)-1,min(len(t),130)).astype(int)]))
    return f0,B,fs,fits(t[ix],e[:,ix],fl[:,ix],L)
