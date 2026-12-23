from common import *
d=sys.argv[1]
print('all levels: recording / model, dB, first 0.3 s; then model minus recording above 710, 1400, 2800, 5600 Hz relative to that')
for k in [24,36,48,60,72,84,96]:
    for l in [2,6,10,14,16]:
        a,b=bands(ref(k,l),0.01,.3),bands(mod(k,VEL[l],d),0.01,.3); s=lambda v,i=0:db((10**(v[i:]/10)).sum())
        print(k,'v%-3d'%VEL[l],'%6.1f /%6.1f  '%(s(a),s(b)),' '.join('%5.1f'%((s(b,i)-s(b))-(s(a,i)-s(a))) for i in (5,6,7,8)), '  (rec %s)'%' '.join('%4.0f'%(s(a,i)-s(a)) for i in (5,6,7,8)))
