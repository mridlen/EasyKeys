from common import *
d=sys.argv[1] if len(sys.argv)>1 else 'mod'; layer=int(sys.argv[2]) if len(sys.argv)>2 else 10
print('dB, model minus recording, by octave band; rows: time; first: recording level');print('key  t     '+' '.join(f'{int(e):>6}' for e in EDGES[:-1])+'   all(ref,mod)')
for k in [21,33,45,60,72,84,96,108]:
    r=ref(k,layer); m=mod(k,VEL[layer],d)
    for t,w in [(0,.05),(.05,.2),(.5,.3),(2,.5)]:
        a,b=bands(r,t,w),bands(m,t,w); ta,tb=db((10**(a/10)).sum()),db((10**(b/10)).sum())
        print(f'{k:3} {t:4}  '+' '.join(f'{y-x:6.0f}' if max(x,y)>ta-60 else '     .' for x,y in zip(a,b))+f'  {ta:6.1f} {tb:6.1f}')
