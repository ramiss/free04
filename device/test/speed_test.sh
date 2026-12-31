#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# speed_test.sh <folder with f4linkd (-DSIM), linkpeer>: the speed test against simulated goggles
set -u; X=$1; fail=0; ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fail=1; fi; }
A=$(mktemp -d); trap 'kill $(jobs -p) 2>/dev/null; rm -rf $A' EXIT
for u in t1 t0; do mkdir -p $A/$u/run $A/$u/state; done; echo "host=1c00 set=1 id=2 speed=1" > $A/t1/state/link.conf; echo "host=1c00 set=1 id=2" > $A/t0/state/link.conf
head -c 443 /dev/zero > $A/shm; printf "\\000\\001\\002\\141\\047\\000\\000\\000\\000\\000\\000\\000\\000\\000\\000" >> $A/shm; { head -c 24 /dev/zero; printf "\\001"; } >> $A/shm
for u in t1 t0; do (export F4_SHM=$A/shm F4_ROOT=$A/$u F4_LINK=$A.$u F4_SIM=$A/$u/sim; $X/f4linkd > $A/$u/log 2>&1 & sleep .3; F4_SPEED=1 $X/linkpeer 0 > $A/$u/peer & sleep 11; kill $(jobs -p)) & w="${w:-} $!"; done; wait $w
ok "speed test: every step, then the summary" '[ $(grep -c "goggles got 5: step=" $A/t1/peer) = 18 ] && [ $(grep -c "ok=1" $A/t1/peer) -ge 16 ] && grep -qE "goggles got 5: done=1,out=[1-9][0-9]*,top=1,back=[1-9][0-9]*,many=[1-9]" $A/t1/peer'
ok "every step notes what the radio offers the video" '[ $(grep -c "cap=10081,low=10081" $A/t1/peer) = 18 ]'
ok "no speed test unless the O4 allows it" 'grep -q "goggles got 5: refused=not allowed" $A/t0/peer && ! grep -q "step=" $A/t0/peer'
[ $fail = 0 ] || tail -n 25 $A/t1/log $A/t0/log
exit $fail
