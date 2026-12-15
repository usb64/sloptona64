#!/bin/bash
# The sampler's buckets (game/sampler.c, a GAME_SAMPLE run's log) as inclusive time per function: every
# function in a bucket's inline chain (addr2line -i) is credited with its samples, once per bucket.
# Usage: tools/native/sampler_tree.sh LOG ELF [TOP]; FOCUS=function also lists where it is inlined (the
# caller's function and line) with each site's share.
set -e
log=$1; elf=$2; top=${3:-40}
ADDR2LINE=${N64_INST:-/opt/libdragon}/bin/mips64-elf-addr2line
total=$(grep -o "samples=[0-9]*" "$log" | tail -1 | cut -d= -f2)
grep "^SAMPLE 8" "$log" | awk '{print $2, $3}' > /tmp/sampler_tree.$$
# One addr2line call for all buckets; -a prints each address before its chain (function, file:line pairs).
awk '{print "0x"$1}' /tmp/sampler_tree.$$ | "$ADDR2LINE" -a -f -i -e "$elf" > /tmp/sampler_tree_names.$$
FOCUS="$FOCUS" python3 - /tmp/sampler_tree.$$ /tmp/sampler_tree_names.$$ "$total" "$top" <<'PY'
import sys, os, collections
counts = {int(a, 16): int(n) for a, n in (l.split() for l in open(sys.argv[1]))}
total, top = int(sys.argv[3]), int(sys.argv[4])
chains, locs, addr = {}, {}, None
lines = open(sys.argv[2]).read().split("\n")
for k, l in enumerate(lines):
    if l.startswith("0x") and len(l) >= 10 and all(c in "0123456789abcdef" for c in l[2:]):
        addr = int(l, 16); chains[addr] = []; pair = 0
    elif addr is not None and l:
        if pair % 2 == 0: chains[addr].append(l.split(".")[0])   # function names: .constprop/.part dropped
        else: locs.setdefault(addr, []).append(l.split("/")[-1].split(" ")[0])
        pair += 1
incl, self_ = collections.Counter(), collections.Counter()
for a, n in counts.items():
    funcs = chains.get(a) or ["?"]
    self_[funcs[0]] += n
    for f in set(funcs): incl[f] += n
focus, sites = os.environ.get("FOCUS"), collections.Counter()
for a, n in counts.items():
    funcs = chains.get(a) or []
    if focus in funcs:
        k = funcs.index(focus)
        # the caller and the line in it that calls (addr2line gives the call site with the caller)
        sites["%s %s" % (funcs[k + 1] if k + 1 < len(funcs) else "-", locs[a][k + 1] if a in locs and k + 1 < len(locs[a]) else "?")] += n
print("inclusive  self  function (of %d samples)" % total)
for f, n in incl.most_common(top):
    print("%6.2f%% %6.2f%%  %s" % (n * 100 / total, self_[f] * 100 / total, f))
if focus:
    print("\n%s, by where it is inlined:" % focus)
    for site, n in sites.most_common(25): print("%6.2f%%  %s" % (n * 100 / total, site))
PY
rm -f /tmp/sampler_tree.$$ /tmp/sampler_tree_names.$$
