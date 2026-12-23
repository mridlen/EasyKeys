from partials import *; import pickle
R=pickle.load(open(f'{P}/ref_14.pkl','rb'))
def lp(x): return x
r=lambda x,t,w:db((x[int(t*SR):int((t+w)*SR)]**2).mean())
print('key vel | rec total | strings alone | board alone (dB) at 0-30ms, 30-100ms, 200-400ms || by band 0-60ms: rec / strings / board')
for k in [24,36,48,60,72,84,96,102,108]:
    for l in (6,14):
        v=VEL[l]; a=ref(k,l); s=mod(k,v,'b0'); b=mod(k,v,sys.argv[1])-s
        print(k,v,' | '.join(' '.join('%4.0f'%r(x,t,w) for t,w in [(0,.03),(.03,.07),(.2,.2)]) for x in (a,s,b)),'||',' / '.join(' '.join('%4.0f'%q for q in bands(x,0,.06)[1:9]) for x in (a,s,b)))
