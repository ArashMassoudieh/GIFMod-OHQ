import sys, os; sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../tools/gifmod2ohq'))
from compare import read_pairs, interp
from compare_wq import ohq_name
g=read_pairs('legacy/prtcl_output_experiment1.txt'); g.update(read_pairs('legacy/wq_output_experiment1.txt')); g.update(read_pairs('legacy/hydro_output_experiment1.txt'))
o=read_pairs('output.txt')
for a,b in [x.split('|') for x in sys.argv[1:]]:
  ts=g.get(a); 
  if ts is None: print('no legacy',a); continue
  t0=ts[0][0]; T=ts[-1][0]
  row=[]
  for f in (0.001,0.01,0.05,0.2,0.5,1.0):
    t=t0+f*(T-t0); row.append('%.3g/%.3g'%(interp(ts,t), interp(o[b],t) if b in o else float('nan')))
  print(a[:36].ljust(36),' '.join(row))
