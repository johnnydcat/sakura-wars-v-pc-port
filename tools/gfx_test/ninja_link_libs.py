#!/usr/bin/env python3
"""Print the third-party link libraries of an executable in an existing aurora build tree (build.ninja), one
per line, as absolute paths, without aurora's own archives. Lets gfx_test reuse build-aurora32 (Dawn and all)
instead of configuring aurora again.  Usage: ninja_link_libs.py BUILD_DIR TARGET"""
import os, shlex, sys

build, target = sys.argv[1], sys.argv[2]
lines = open(os.path.join(build, 'build.ninja')).read().split('\n')
inside = False
for l in lines:
    if l.startswith('build %s:' % target) or l.startswith('build %s ' % target):
        inside = True
        continue
    if inside and l.strip().startswith('LINK_LIBRARIES ='):
        out, seen = [], set()
        for tok in shlex.split(l.split('=', 1)[1]):
            if '/libaurora_' in tok or tok.startswith('aurora/libaurora_'):
                continue
            if not tok.startswith('-') and not os.path.isabs(tok):
                tok = os.path.normpath(os.path.join(build, tok))
            if tok not in seen:
                seen.add(tok)
                out.append(tok)
        print(';'.join(out))
        sys.exit(0)
    if inside and l.startswith('build '):
        break
sys.exit('no LINK_LIBRARIES for %s in %s/build.ninja' % (target, build))
