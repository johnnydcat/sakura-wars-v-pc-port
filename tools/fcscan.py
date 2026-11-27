#!/usr/bin/env python3
# fcscan.py [sum|CATEGORY]: classifies every FourCC-looking 32-bit constant in the decompilation's src/.
# The decompilation is $SWV_DECOMP_DIR, else ../sakura-wars-so-long-my-love-sakens next to the port checkout
# (found from this script's location).
import re,glob,sys,collections,os
decomp=os.environ.get('SWV_DECOMP_DIR') or os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','sakura-wars-so-long-my-love-sakens')
root=os.path.join(os.path.realpath(decomp),'src','')
if not os.path.isdir(root): sys.exit('fcscan: no decompilation sources at %s (set SWV_DECOMP_DIR)'%root)
files=sorted(glob.glob(root+'**/*.c',recursive=True)+glob.glob(root+'**/*.cpp',recursive=True)+glob.glob(root+'**/*.h',recursive=True))
hexre=re.compile(r'0x([0-9A-Fa-f]{8})(?:[uU]?[lL]{0,2})\b')  # with a U/L suffix too: 0x4D434349U ("MCCI") was missed without
def fourcc(v):
    b=v.to_bytes(4,'big')
    if not all((48<=c<=57) or (65<=c<=90) or (97<=c<=122) or c in (32,95) for c in b): return None
    if sum(65<=c<=90 or 97<=c<=122 for c in b)<2: return None
    return b.decode()
res=[]
for f in files:
    try: lines=open(f,errors='replace').read().split('\n')
    except: continue
    for i,l in enumerate(lines):
        for m in hexre.finditer(l):
            v=int(m.group(1),16); t=fourcc(v)
            if not t: continue
            pre=l[:m.start()]; post=l[m.end():]
            if re.search(r'SWV_FOURCC\(\s*$',pre) or re.search(r'SWV_SWAP32\([^)]*$',pre): cat='wrapped'
            elif l.lstrip().startswith(('/*','//','*')) or '/*' in pre and '*/' not in pre[pre.rfind('/*'):]: cat='comment'
            elif re.search(r'(==|!=)\s*(\([^()]*\)\s*)?$',pre) or re.match(r'\s*(==|!=)',post) or re.search(r'\bcase\s*$',pre): cat='compare'
            elif re.search(r'(\w+)\s*\((?:[^()]|\([^()]*\))*$',pre) and not re.search(r'\b(if|while|switch|return|sizeof)\s*\((?:[^()]|\([^()]*\))*$',pre):
                cat='arg:'+re.findall(r'(\w+)\s*\((?:[^()]|\([^()]*\))*$',pre)[-1]
            elif re.search(r'(?<![=!<>])=\s*(\(\w+\s*\*?\)\s*)?$',pre): cat='store'
            elif re.search(r'[{,]\s*$',pre) or re.match(r'\s*[,}]',post): cat='table'
            else: cat='other'
            res.append((cat,f[len(root):],i+1,t,l.strip()[:160]))
mode=sys.argv[1] if len(sys.argv)>1 else 'sum'
c=collections.Counter(r[0] if not r[0].startswith('arg:') else 'arg' for r in res)
if mode=='sum':
    print(c)
    a=collections.Counter(r[0] for r in res if r[0].startswith('arg:'))
    for k,v in a.most_common(80): print(v,k)
else:
    for r in res:
        if r[0]==mode or (mode=='arg' and r[0].startswith('arg:')) or r[0]==('arg:'+mode): print(*r,sep=' | ')
