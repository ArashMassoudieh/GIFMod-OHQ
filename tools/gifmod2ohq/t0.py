import sys
src=open('/root/work/gifmod2ohq/compare.py').read().split('g = read_pairs')[0]; exec(src)
g=read_pairs(sys.argv[1]); o=read_pairs(sys.argv[2]); T=float(sys.argv[3]) if len(sys.argv)>3 else None
for name, ts in g.items():
    kind,obj=name.split('_',1); obj=obj.replace(',',' ')
    tgt={'S':obj+'_Storage','H':obj+'_head','Q':obj+'_flow'}.get(kind)
    if tgt not in o: print('missing',tgt); continue
    t = ts[0][0] if T is None else T
    a=interp(ts,t); b=interp(o[tgt],t)
    flag='' if abs(a-b)<=1e-6+1e-3*abs(a) else '  <<<'
    print('%-50s %14.6g %14.6g%s'%(name,a,b,flag))
