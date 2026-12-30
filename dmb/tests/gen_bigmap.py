#!/usr/bin/env python3
"""Writes bigmap.dme + bigmap.dmm (a 300x300 = 90,000 tile map) for stock DreamMaker.

On a map this size the map run data frames as hundreds of thousands of valid-looking var-init entries, so a
loader that finds the var-init array by its longest valid run anchors in the map instead of on the real array.

  gen_bigmap.py OUTDIR [W H [NTYPES [PAD]]]      then compile OUTDIR/bigmap.dme with DreamMaker
"""
import os
import sys

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
# optional: WIDTH HEIGHT NTYPES
W = int(sys.argv[2]) if len(sys.argv) > 2 else 300
H = int(sys.argv[3]) if len(sys.argv) > 3 else 300
NTYPES = int(sys.argv[4]) if len(sys.argv) > 4 else 0
PAD = int(sys.argv[5]) if len(sys.argv) > 5 else 0  # unique strings; 72000 makes the world WIDE
x = 12345
rows = []
for r in range(H):
    row = []
    for c in range(W):
        x = (x * 1103515245 + 12345) & 0x7fffffff
        row.append('abc'[((c // 7) + (r // 3) + (((x >> 16) % 2) if c % 5 == 0 else 0)) % 3])
    rows.append(''.join(row))
open(os.path.join(out, 'bigmap.dmm'), 'w').write(
    '"a" = (/turf/t,/area/ar)\n"b" = (/turf/u,/area/ar)\n"c" = (/turf/t,/area)\n\n(1,1,1) = {"\n' +
    '\n'.join(rows) + '\n"}\n')
trio = '''/datum/hold
	var/name = "h"
	var/a = 1
	var/b = 2
/datum/h2
	var/name = "h"
	var/a = 1
	var/b = 2
/datum/h3
	var/name = "h3"
	var/a = 3
	var/b = 4
'''
same = ''.join('/datum/n%d\n\tvar/name = "h"\n\tvar/a = 1\n\tvar/b = 2\n' % i for i in range(NTYPES))
open(os.path.join(out, 'bigmap.dme'), 'w').write('#include "bigmap.dmm"\n' + (same if NTYPES else trio) + '''/turf/t
	name = "tt"
/turf/u
	name = "uu"
	density = 1
/area/ar
	name = "ar"
/world/New()
	world.log << "big [world.maxx]x[world.maxy]"
	del(world)
''' + ''.join('/proc/pad_%d()\n\treturn list(%s)\n' % (f, ', '.join('"padstr_%d_%d"' % (f, k) for k in range(60)))
              for f in range((PAD + 59) // 60)))
