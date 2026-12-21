import sys, lupa
L=lupa.LuaRuntime(); src=open(sys.argv[1],encoding='utf-8').read()
r=L.eval('function(s) local f,e=(loadstring or load)(s) return f and "syntax OK" or e end')(src); print(r)
