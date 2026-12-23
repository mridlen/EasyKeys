from partials import *; import pickle; from multiprocessing import Pool
def job(a):
    k,l=a; f0,B,fs,A=analyse(ref(k,l),k); return a,(f0,B,fs,A)
if __name__=='__main__':
    ls=[int(v) for v in sys.argv[1].split(',')]
    with Pool(3) as p: r=dict(p.imap_unordered(job,[(k,l) for k in KEYS for l in ls]))
    pickle.dump(r,open(f'{P}/ref{PIANO}_{sys.argv[1]}.pkl','wb')); 
    for k in KEYS: f0,B,fs,A=r[(k,ls[0])]; print(k,'c %.1f B %.2e/%.2e n %d'%(1200*np.log2(f0*np.sqrt(1+B)/(440*2**((k-69)/12))),B,model_B(k),len(fs)),' '.join('%.0f:%.0f/%.0f/%.2f'%tuple(a[:4]) for a in A[[i for i in (0,1,2,5,9,19) if i<len(A)]]))
