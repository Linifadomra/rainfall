#!/usr/bin/env python3
import re
import sys

src = sys.argv[1]
out = sys.argv[2]

names = sorted(set(re.findall(r'\bGX_([A-Za-z0-9]+)\s*\(', open(src).read())))
with open(out, 'w') as f:
    f.write('#ifndef GXT_OGC_H\n#define GXT_OGC_H\n\n#include <gccore.h>\n\n')
    for n in names:
        f.write('#define GX%s GX_%s\n' % (n, n))
    f.write('\n#include <gxt/ogc_extra.h>\n\n#endif\n')
