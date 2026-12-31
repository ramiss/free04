#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# limit_test.sh <folder with f4linkd (-DSIM), linkpeer>: weak link, the user's limit, mods that need more
set -u; X=$1; fail=0; ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fail=1; fi; }
A=$(mktemp -d); trap 'kill $(jobs -p) 2>/dev/null; rm -rf $A' EXIT
unit() { export F4_ROOT=$A/$1 F4_LINK=$A.$1 F4_SIM=$A/$1/sim; mkdir -p $F4_ROOT/run/outbox $F4_ROOT/state; [ "${2:-}" ] && echo "host=1c00 set=1 id=2" > $F4_ROOT/state/link.conf; $X/f4linkd > $F4_ROOT/log 2>&1 & }
cap() { { head -c 443 /dev/zero; printf "\\000\\001\\002\\$(printf %03o $(($1 & 255)))\\$(printf %03o $(($1 >> 8 & 255)))\\$(printf %03o $(($1 >> 16)))"; head -c 33 /dev/zero; printf "\\$(printf %03o ${2:-1})"; head -c 20 /dev/zero; } > $A/shm.n; cat $A/shm.n > ${3:-$A/shm}; }
export F4_SHM=$A/shm; cap 9600; unit w on; sleep .3; F4_SHARE=4 $X/linkpeer 0 > $A/w/peer & sleep 4; $X/linkpeer listen 4 > $A/w/lim; sleep .1
cap 2000; sleep 1; $X/linkpeer send 9 later > $A/w/s1 & sleep .3; $X/linkpeer urgent 9 now > $A/w/s2; sleep .5; held=$(grep -c "got 9: later" $A/w/peer); cap 125000; sleep 3.5; $X/linkpeer listen 4 >> $A/w/lim
cap 9600; sleep 1; $X/linkpeer need 7 500000 & sleep 2.2; cat $A/w/peer > $A/w/peer1
unit z on; sleep .3; F4_SHARE=0 $X/linkpeer 0 > $A/z/peer & sleep 1.5; $X/linkpeer send 9 no > $A/z/s1; $X/linkpeer urgent 9 no > $A/z/s2; sleep .5
ok "0 %: no message goes, not even an urgent one" '[ $(cat $A/z/s1 $A/z/s2 | grep -c "result 0") = 2 ] && ! grep -q "got 9" $A/z/peer && grep -q "mode=3,share=0" $A/z/peer'
ok "a mod that needs more is named to the goggles" 'grep -q "share=4,need=42,by=Test mod" $A/w/peer1'
ok "a weak link: urgent messages go, the rest waits and then arrives" '[ $held = 0 ] && grep -q "got 9: now" $A/w/peer && grep -q "got 9: later" $A/w/peer && grep -q "weak link" $A/w/log && grep -q "all messages again" $A/w/log'
ok "mods are told the limit" 'grep -q "lim=48000,mode=0,share=4" $A/w/lim'
[ $fail = 0 ] || { tail -n 8 $A/w/log $A/w/peer $A/w/lim $A/w/s1; }
exit $fail
