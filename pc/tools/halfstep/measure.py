# The half step ahead (src/machine/vunit_halfstep.cpp, docs/GRAPHICS.md): how far its things lie from the middle between
# the game's two pictures. measure.py <file>, the file made by the headless tool with HALFSTEP=<file>, e.g. in a race:
#   HALFSTEP=us.csv DEFAULT_NV=1 NORASTER=1 JIT=1 STEADY=3 AUTOPILOT=1 cruisn_headless.exe --rom crusnusa.zip --ver 4.5
#   --frames 7000 --autoplay --shot x.png
# Every seventh picture from frame 2600 on. HALFSHOT=<from>,<to>,<directory>: the pictures (g the game's, h the copy's).
import sys, numpy as np
R=[];cur=None;take=False;n=0;miss=0
for l in open(sys.argv[1]):
    p=l.rstrip().split(",")
    if len(p)!=9: continue
    if p[0]!=cur: cur=p[0]; n+=1; take=n%7==0
    if not take or int(cur)<2600: continue
    if p[5]=="-1": miss+=1; continue
    R.append((int(cur),float(p[6]),float(p[7]),float(p[8])))
R=np.array(R); fr,mv,off,al=R.T
u,inv=np.unique(fr,return_inverse=True); o=np.argsort(inv,kind="stable"); s=np.split(o,np.searchsorted(inv[o],np.arange(1,len(u))))
med=np.array([np.median(off[i]) for i in s])
m=mv>2
print("%-9s pictures %5d runs %7d missing %3d | median run of a picture: 50%% %.3f 90%% %.3f 99%% %.3f max %.2f px | runs that move: off >1 px %.2f %%, whole step %.2f %%"%(sys.argv[1][:-4],len(u),len(R),miss,*np.percentile(med,(50,90,99)),med.max(),100*(off[m]>1).mean(),100*((al[m]>.9)&(al[m]<1.1)).mean()))
print("          worst:",["f%d %.1f"%(u[i],med[i]) for i in np.argsort(-med)[:5]])
