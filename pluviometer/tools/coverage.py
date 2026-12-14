#!/usr/bin/env python3
import glob
import os
import re
import sys

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
inc = os.path.join(root, '..', 'include', 'dolphin')

declared = set()
for path in [os.path.join(inc, 'gx.h')] + glob.glob(os.path.join(inc, 'gx', '*.h')):
    if os.path.basename(path) in ('GXPriv.h', 'GXVerify.h', 'GXCommandList.h'):
        continue
    text = open(path).read()
    declared |= set(re.findall(r'^[A-Za-z_][A-Za-z0-9_ \*]*?\b(GX[A-Za-z0-9_]+)\s*\(', text, re.M))

used = set()
sources = glob.glob(os.path.join(root, 'tests', '**', '*.c'), recursive=True) + glob.glob(os.path.join(root, 'include', 'gxt', '*.h'))
for path in sources:
    used |= set(re.findall(r'\b(GX[A-Za-z0-9_]+)\s*\(', open(path).read()))

covered = sorted(declared & used)
missing = sorted(declared - used)
print('GX functions covered: %d / %d (%.0f%%)' % (len(covered), len(declared), 100.0 * len(covered) / max(1, len(declared))))
if '--list' in sys.argv:
    print('\nnot covered:')
    for name in missing:
        print('  ' + name)
