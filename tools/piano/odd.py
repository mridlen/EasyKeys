# partials that stand out: far more boost than their neighbours need, with a fade too quick to be a string's
import pickle,re,os,sys; P=os.path.dirname(os.path.abspath(__file__))
import numpy as np
for p in ('','steinway','knight'):
    d=pickle.load(open(f'{P}/rows{p}.pkl','rb')); r=[[int(v) for v in re.findall(r'-?\d+',x)] for x in d['rows']]; n=0
    for q,k in enumerate(d['keys']):
        x=np.array(r[d['first'][q]:d['first'][q+1]],float); g=x[:,0]/2
        for i in range(len(g)):
            nb=np.median(g[max(0,i-3):i+4]); rate=10**(x[i,1]/90)
            if (g[i]>nb+14 and rate>150) or g[i]>40: n+=1; print(p or 'grand',k,'partial',i+1,'gain %.0f near %.0f fast %.0f dB/s share %.2f'%(g[i],nb,rate,x[i,3]/255))
    print(p,n)
