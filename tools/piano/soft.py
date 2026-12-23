# how each partial falls when played softer, beside a strong blow: recording and model
from partials import *; import pickle
from multiprocessing import Pool
R=pickle.load(open(f'{P}/ref_14.pkl','rb')); d=sys.argv[1]; LS=[2,6,10,16]; KS=[24,30,36,42,48,54,60,66,72,78,84,90,96]
def lv(x,k,fs):
    t,e,fl,L=envelopes(x[:int(.5*SR)],k,fs,.45); u=(t>=L*.6)&(t<.25); return db(e[:,u].mean(1)),db(fl[:,u].mean(1))
def job(k):
    fs=R[(k,14)][2][:40]; fm=track(mod(k,105,d),k)[2][:len(fs)]; fs=fs[:len(fm)]; o={}
    for l in LS+[14]: o[l]=(lv(ref(k,l),k,fs),lv(mod(k,VEL[l],d),k,fm))
    return k,fs,o
if __name__=='__main__':
    E=[0,400,800,1600,3200,6400,12000]; print('fall from v105 in dB, recording/model, by partial frequency from',E[:-1])
    with Pool(3) as p: res=p.map(job,KS)
    pickle.dump(res,open(f'{P}/soft.pkl','wb'))
    for k,fs,o in res:
        for l in LS:
            r=[]
            for a,b in zip(E,E[1:]):
                m=(fs>=a)&(fs<b); m&=(o[14][0][0]>o[14][0][1]+15)&(o[l][0][0]>o[l][0][1]+5)
                r.append('%4.0f/%4.0f'%(np.mean((o[l][0][0]-o[14][0][0])[m]),np.mean((o[l][1][0]-o[14][1][0])[m])) if m.any() else '    .    ')
            print(k,'v%-3d'%VEL[l],'  '.join(r))
