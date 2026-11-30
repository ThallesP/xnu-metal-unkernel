"""Remove objects from an incremental port build whose source is no longer listed."""
import os
import sys

keep = {l.strip().replace(':', '__').replace('/', '__') + '.o' for l in open(sys.argv[1]) if l.strip()}
for f in os.listdir(sys.argv[2]):
    base = f[:-2] if f.endswith('.o.d') else f[:-4] if f.endswith('.o.cmd') else f
    if base.endswith('.o') and base not in keep:
        os.remove(os.path.join(sys.argv[2], f))
